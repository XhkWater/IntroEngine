#include "script/scripting.h"

#include "scene/scene.h"
#include "core/i18n.h"

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#undef GetClassName

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <iterator>
#include <map>
#include <mutex>
#include <sstream>

#ifndef INTRO_SOURCE_DIR
#define INTRO_SOURCE_DIR "."
#endif

namespace intro {
namespace {

// ---------------------------------------------------------------------------
// Tokenizer + lightweight component parser
// ---------------------------------------------------------------------------

enum class TokKind { Ident, Number, Punct };

struct Tok {
    TokKind kind = TokKind::Punct;
    std::string text;
    // Byte range in the original source. Populated by Tokenize so source
    // fix-ups (for example a forgiving component-class semicolon) can insert
    // text without changing line numbers or user-authored formatting.
    size_t begin = 0;
    size_t end = 0;
    // Decoded contents for quoted / raw string literals (kind remains Punct
    // with text == "\"\"" so the rest of the lightweight parser can keep
    // treating literals as opaque tokens).
    std::string literal;
};

std::string DecodeQuotedLiteral(const std::string& src, size_t start, size_t end) {
    size_t quote = start;
    while (quote < end && src[quote] != '"') {
        ++quote;
    }
    if (quote >= end) {
        return {};
    }
    const bool raw = quote > start && src[quote - 1] == 'R';
    if (raw) {
        const size_t open = src.find('(', quote + 1);
        if (open == std::string::npos || open >= end) {
            return {};
        }
        const std::string delimiter = src.substr(quote + 1, open - quote - 1);
        const std::string terminator = ")" + delimiter + "\"";
        if (end < terminator.size()) {
            return {};
        }
        const size_t close = end - terminator.size();
        if (close <= open || src.compare(close, terminator.size(), terminator) != 0) {
            return {};
        }
        return src.substr(open + 1, close - open - 1);
    }
    if (end <= quote + 2) {
        return {};
    }
    std::string out;
    const size_t contentEnd = end - 1;
    for (size_t i = quote + 1; i < contentEnd; ++i) {
        const char c = src[i];
        if (c != '\\' || i + 1 >= contentEnd) {
            out.push_back(c);
            continue;
        }
        const char e = src[++i];
        switch (e) {
        case 'n': out.push_back('\n'); break;
        case 'r': out.push_back('\r'); break;
        case 't': out.push_back('\t'); break;
        case 'a': out.push_back('\a'); break;
        case 'b': out.push_back('\b'); break;
        case 'f': out.push_back('\f'); break;
        case 'v': out.push_back('\v'); break;
        case '\\': out.push_back('\\'); break;
        case '"': out.push_back('"'); break;
        case '\'': out.push_back('\''); break;
        case '?': out.push_back('?'); break;
        case 'x': {
            int value = 0;
            int digits = 0;
            while (i + 1 < contentEnd && digits < 2) {
                const char h = src[i + 1];
                int d = -1;
                if (h >= '0' && h <= '9') d = h - '0';
                else if (h >= 'a' && h <= 'f') d = h - 'a' + 10;
                else if (h >= 'A' && h <= 'F') d = h - 'A' + 10;
                if (d < 0) break;
                value = value * 16 + d;
                ++i;
                ++digits;
            }
            out.push_back(static_cast<char>(value));
            break;
        }
        case 'u':
        case 'U': {
            const int digits = e == 'u' ? 4 : 8;
            unsigned int cp = 0;
            int got = 0;
            for (int k = 0; k < digits && i + 1 < contentEnd; ++k) {
                const char h = src[i + 1];
                int d = -1;
                if (h >= '0' && h <= '9') d = h - '0';
                else if (h >= 'a' && h <= 'f') d = h - 'a' + 10;
                else if (h >= 'A' && h <= 'F') d = h - 'A' + 10;
                if (d < 0) break;
                cp = cp * 16 + static_cast<unsigned int>(d);
                ++i;
                ++got;
            }
            if (got == digits) {
                if (cp <= 0x7F) {
                    out.push_back(static_cast<char>(cp));
                } else if (cp <= 0x7FF) {
                    out.push_back(static_cast<char>(0xC0 | (cp >> 6)));
                    out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
                } else if (cp <= 0xFFFF) {
                    out.push_back(static_cast<char>(0xE0 | (cp >> 12)));
                    out.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
                    out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
                } else if (cp <= 0x10FFFF) {
                    out.push_back(static_cast<char>(0xF0 | (cp >> 18)));
                    out.push_back(static_cast<char>(0x80 | ((cp >> 12) & 0x3F)));
                    out.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
                    out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
                }
            }
            break;
        }
        default:
            if (e >= '0' && e <= '7') {
                int value = e - '0';
                for (int k = 0; k < 2 && i + 1 < contentEnd &&
                                src[i + 1] >= '0' && src[i + 1] <= '7'; ++k) {
                    value = value * 8 + (src[++i] - '0');
                }
                out.push_back(static_cast<char>(value));
            } else {
                out.push_back(e);
            }
            break;
        }
    }
    return out;
}

bool IsIdentStart(char c) {
    const unsigned char byte = static_cast<unsigned char>(c);
    // Bytes >= 0x80 are part of UTF-8 encoded identifiers (for example a
    // Chinese field name). Accepting any such byte as an identifier character
    // keeps the tokenizer byte-oriented while letting MSVC's /utf-8 source
    // handling validate the actual Unicode identifier.
    return std::isalpha(byte) != 0 || byte >= 0x80 || c == '_' || c == '$';
}

bool IsIdentChar(char c) {
    const unsigned char byte = static_cast<unsigned char>(c);
    return std::isalnum(byte) != 0 || byte >= 0x80 || c == '_' || c == '$';
}

// Recognizes the start of a C++ raw string literal (R"delim(...)delim",
// including u8R / uR / UR / LR prefixes) and returns the index of its opening
// double quote. Ordinary string prefixes (L"...", u8"...") deliberately do
// not match: they are handled by the normal quoted-literal path.
bool IsRawStringStart(const std::string& src, size_t i, size_t n, size_t& quoteIndex) {
    size_t j = i;
    if (i + 1 < n && src[i] == 'u' && src[i + 1] == '8') {
        j = i + 2;
    } else if (src[i] == 'u' || src[i] == 'U' || src[i] == 'L' || src[i] == 'R') {
        j = i + 1;
    } else {
        return false;
    }
    if (j + 1 < n && src[j] == 'R' && src[j + 1] == '"') {
        quoteIndex = j + 1;
        return true;
    }
    // No prefix: the caller already stands on 'R'.
    if (src[i] == 'R' && i + 1 < n && src[i + 1] == '"') {
        quoteIndex = i + 1;
        return true;
    }
    return false;
}

std::vector<Tok> Tokenize(const std::string& src) {
    std::vector<Tok> out;
    size_t i = 0;
    const size_t n = src.size();
    while (i < n) {
        const char c = src[i];
        if (std::isspace(static_cast<unsigned char>(c)) != 0) {
            ++i;
            continue;
        }
        if (c == '/' && i + 1 < n && src[i + 1] == '/') {
            i += 2;
            while (i < n && src[i] != '\n') {
                ++i;
            }
            continue;
        }
        if (c == '/' && i + 1 < n && src[i + 1] == '*') {
            i += 2;
            while (i + 1 < n && !(src[i] == '*' && src[i + 1] == '/')) {
                ++i;
            }
            i = std::min(n, i + 2);
            continue;
        }
        if (c == 'R' || c == 'u' || c == 'U' || c == 'L') {
            size_t quoteIndex = 0;
            if (IsRawStringStart(src, i, n, quoteIndex)) {
                const size_t start = i;
                size_t j = quoteIndex + 1;
                std::string delimiter;
                while (j < n && src[j] != '(' && src[j] != ')' && src[j] != '\\' &&
                       std::isspace(static_cast<unsigned char>(src[j])) == 0) {
                    delimiter.push_back(src[j]);
                    ++j;
                }
                if (j < n && src[j] == '(') {
                    const std::string terminator = ")" + delimiter + "\"";
                    const size_t closing = src.find(terminator, j + 1);
                    if (closing != std::string::npos) {
                        i = closing + terminator.size();
                        out.push_back({TokKind::Punct, "\"\"", start, i,
                                       DecodeQuotedLiteral(src, start, i)});
                        continue;
                    }
                }
                // Malformed or unterminated raw literal: do not tokenize its
                // contents as code (which could otherwise invent classes or
                // fields). The real C++ compiler will report the syntax error.
                i = n;
                out.push_back({TokKind::Punct, "\"\"", start, i,
                               DecodeQuotedLiteral(src, start, i)});
                continue;
            }
        }
        if (c == '"' || c == '\'') {
            const char quote = c;
            const size_t start = i;
            ++i;
            while (i < n) {
                if (src[i] == '\\' && i + 1 < n) {
                    i += 2;
                    continue;
                }
                if (src[i] == quote) {
                    ++i;
                    break;
                }
                ++i;
            }
            out.push_back({TokKind::Punct, "\"\"", start, i,
                           quote == '"' ? DecodeQuotedLiteral(src, start, i)
                                        : std::string()});
            continue;
        }
        if (IsIdentStart(c)) {
            const size_t start = i;
            ++i;
            while (i < n && IsIdentChar(src[i])) {
                ++i;
            }
            out.push_back({TokKind::Ident, src.substr(start, i - start), start, i});
            continue;
        }
        if (std::isdigit(static_cast<unsigned char>(c)) != 0 ||
            (c == '.' && i + 1 < n &&
             std::isdigit(static_cast<unsigned char>(src[i + 1])) != 0)) {
            const size_t start = i;
            bool seenExponent = false;
            ++i;
            while (i < n) {
                const char ch = src[i];
                if (std::isalnum(static_cast<unsigned char>(ch)) != 0 || ch == '.') {
                    seenExponent = (ch == 'e' || ch == 'E' || ch == 'p' || ch == 'P');
                    ++i;
                    continue;
                }
                if ((ch == '+' || ch == '-') && seenExponent) {
                    seenExponent = false;
                    ++i;
                    continue;
                }
                break;
            }
            out.push_back({TokKind::Number, src.substr(start, i - start), start, i});
            continue;
        }
        if (c == ':' && i + 1 < n && src[i + 1] == ':') {
            out.push_back({TokKind::Punct, "::", i, i + 2});
            i += 2;
            continue;
        }
        out.push_back({TokKind::Punct, std::string(1, c), i, i + 1});
        ++i;
    }
    return out;
}

bool ParseFloatToken(const std::string& text, float& out) {
    std::string cleaned;
    cleaned.reserve(text.size());
    for (char c : text) {
        if (c == 'f' || c == 'F' || c == 'd' || c == 'D' || c == 'l' || c == 'L') {
            continue;
        }
        cleaned.push_back(c);
    }
    if (cleaned.empty()) {
        return false;
    }
    char* end = nullptr;
    const double value = std::strtod(cleaned.c_str(), &end);
    if (end == cleaned.c_str()) {
        return false;
    }
    out = static_cast<float>(value);
    return true;
}

struct ParsedValue {
    float values[4] = {0.0f, 0.0f, 0.0f, 0.0f};
    std::string text;
    bool any = false;
};

bool IsVectorConstant(const std::string& name, ParsedValue& out) {
    if (name == "up") {
        out.values[0] = 0.0f; out.values[1] = 1.0f; out.values[2] = 0.0f;
    } else if (name == "down") {
        out.values[0] = 0.0f; out.values[1] = -1.0f; out.values[2] = 0.0f;
    } else if (name == "left") {
        out.values[0] = -1.0f; out.values[1] = 0.0f; out.values[2] = 0.0f;
    } else if (name == "right") {
        out.values[0] = 1.0f; out.values[1] = 0.0f; out.values[2] = 0.0f;
    } else if (name == "forward") {
        out.values[0] = 0.0f; out.values[1] = 0.0f; out.values[2] = -1.0f;
    } else if (name == "back") {
        out.values[0] = 0.0f; out.values[1] = 0.0f; out.values[2] = 1.0f;
    } else if (name == "one") {
        out.values[0] = 1.0f; out.values[1] = 1.0f; out.values[2] = 1.0f;
    } else if (name == "zero") {
        out.values[0] = 0.0f; out.values[1] = 0.0f; out.values[2] = 0.0f;
    } else {
        return false;
    }
    out.any = true;
    return true;
}

ParsedValue ParseInitializer(const std::vector<Tok>& toks, size_t begin, size_t end,
                             ScriptFieldType type) {
    ParsedValue result;
    if (type == ScriptFieldType::String) {
        for (size_t i = begin; i < end; ++i) {
            const Tok& t = toks[i];
            if (t.kind == TokKind::Punct && t.text == "\"\"") {
                result.text = t.literal;
                result.any = true;
                break;
            }
        }
        return result;
    }
    if (type == ScriptFieldType::Vector2 || type == ScriptFieldType::Vector3 ||
        type == ScriptFieldType::Vector4) {
        const int maxComponents = type == ScriptFieldType::Vector2
                                      ? 2
                                      : (type == ScriptFieldType::Vector3 ? 3 : 4);
        bool negateNext = false;
        int index = 0;
        for (size_t i = begin; i < end; ++i) {
            const Tok& t = toks[i];
            if (t.kind == TokKind::Punct) {
                if (t.text == "-") {
                    negateNext = true;
                } else if (t.text == "+") {
                    // sign only
                }
                continue;
            }
            if (t.kind == TokKind::Ident && type == ScriptFieldType::Vector3) {
                ParsedValue constant;
                if (IsVectorConstant(t.text, constant)) {
                    for (int k = 0; k < 3; ++k) {
                        result.values[k] = constant.values[k];
                    }
                    result.any = true;
                    break;
                }
                if (negateNext) {
                    negateNext = false;
                }
                continue;
            }
            if (t.kind == TokKind::Number && index < maxComponents) {
                float v = 0.0f;
                if (ParseFloatToken(t.text, v)) {
                    result.values[index++] = negateNext ? -v : v;
                    result.any = true;
                }
                negateNext = false;
            }
        }
        return result;
    }
    for (size_t i = begin; i < end; ++i) {
        const Tok& t = toks[i];
        if (t.kind == TokKind::Number) {
            float v = 0.0f;
            if (ParseFloatToken(t.text, v)) {
                if (type == ScriptFieldType::Int || type == ScriptFieldType::GameObject) {
                    v = static_cast<float>(static_cast<int>(v));
                } else if (type == ScriptFieldType::Bool) {
                    v = v != 0.0f ? 1.0f : 0.0f;
                }
                result.values[0] = v;
                result.any = true;
                return result;
            }
        } else if (t.kind == TokKind::Ident) {
            if (t.text == "true") {
                result.values[0] = 1.0f;
                result.any = true;
                return result;
            }
            if (t.text == "false") {
                result.values[0] = 0.0f;
                result.any = true;
                return result;
            }
        } else if (t.text == "-") {
            if (i + 1 < end && toks[i + 1].kind == TokKind::Number) {
                float v = 0.0f;
                if (ParseFloatToken(toks[i + 1].text, v)) {
                    if (type == ScriptFieldType::Int || type == ScriptFieldType::GameObject) {
                        v = static_cast<float>(static_cast<int>(v));
                    }
                    result.values[0] = -v;
                    result.any = true;
                    return result;
                }
            }
        }
    }
    return result;
}

// Returns the index just past the `}` matching the `{` at openIndex. A
// missing terminator is reported as toks.size() + 1, because "just past the
// final token" is also a valid successful result for a brace at end of file.
size_t MatchBrace(const std::vector<Tok>& toks, size_t openIndex) {
    int depth = 0;
    for (size_t i = openIndex; i < toks.size(); ++i) {
        if (toks[i].kind != TokKind::Punct) {
            continue;
        }
        if (toks[i].text == "{") {
            ++depth;
        } else if (toks[i].text == "}") {
            --depth;
            if (depth == 0) {
                return i + 1;
            }
        }
    }
    return toks.size() + 1;
}

// Skips a balanced pair of punctuation tokens starting at openIndex and
// returns the index just past the matching close token. `end` is returned
// when the pair is not closed before the end of the class body, so callers
// can never run past the class while looking for an initializer's ';'.
bool ParseFieldTypeAt(const std::vector<Tok>& toks, size_t& i, size_t end,
                      ScriptFieldType& type);
size_t SkipAttributes(const std::vector<Tok>& toks, size_t i, size_t end);
size_t SkipBalanced(const std::vector<Tok>& toks, size_t openIndex, size_t end,
                    const char* openToken, const char* closeToken);
size_t SkipClassMember(const std::vector<Tok>& toks, size_t start, size_t end);

bool TryParseNetworkVariableDeclaration(const std::vector<Tok>& toks, size_t begin, size_t end,
                                        std::vector<ScriptNetworkVariableInfo>& out,
                                        size_t& after) {
    size_t i = begin;
    // Accept `IE::NetworkVariable<T>`, `::IE::NetworkVariable<T>` and the bare
    // `NetworkVariable<T>` spelling.
    if (i < end && toks[i].kind == TokKind::Punct && toks[i].text == "::") {
        ++i;
    }
    if (i + 2 < end && toks[i].kind == TokKind::Ident &&
        (toks[i].text == "IE" || toks[i].text == "std") &&
        toks[i + 1].kind == TokKind::Punct && toks[i + 1].text == "::") {
        i += 2;
    }
    if (i >= end || toks[i].kind != TokKind::Ident || toks[i].text != "NetworkVariable") {
        return false;
    }
    ++i;
    if (i >= end || toks[i].kind != TokKind::Punct || toks[i].text != "<") {
        return false;
    }
    ++i;
    ScriptFieldType type = ScriptFieldType::Float;
    if (!ParseFieldTypeAt(toks, i, end, type) || i >= end || toks[i].kind != TokKind::Punct ||
        toks[i].text != ">") {
        return false;
    }
    ++i;
    std::vector<ScriptNetworkVariableInfo> parsed;
    for (;;) {
        i = SkipAttributes(toks, i, end);
        if (i >= end || toks[i].kind != TokKind::Ident) {
            return false;
        }
        ScriptNetworkVariableInfo variable;
        variable.name = toks[i].text;
        variable.type = type;
        parsed.push_back(std::move(variable));
        ++i;
        if (i >= end) {
            return false;
        }
        if (toks[i].kind == TokKind::Punct && toks[i].text == ";") {
            after = i + 1;
            for (auto& item : parsed) {
                out.push_back(std::move(item));
            }
            return true;
        }
        if (toks[i].kind == TokKind::Punct && toks[i].text == ",") {
            ++i;
            continue;
        }
        if (!(toks[i].kind == TokKind::Punct &&
              (toks[i].text == "=" || toks[i].text == "{" || toks[i].text == "("))) {
            return false;
        }
        int parenDepth = 0;
        int braceDepth = 0;
        int bracketDepth = 0;
        bool finished = false;
        size_t j = i;
        for (; j < end; ++j) {
            const Tok& token = toks[j];
            if (token.kind != TokKind::Punct) {
                continue;
            }
            if (token.text == "(") {
                ++parenDepth;
            } else if (token.text == ")") {
                if (parenDepth > 0) --parenDepth;
            } else if (token.text == "{") {
                ++braceDepth;
            } else if (token.text == "}") {
                if (braceDepth > 0) --braceDepth;
            } else if (token.text == "[") {
                ++bracketDepth;
            } else if (token.text == "]") {
                if (bracketDepth > 0) --bracketDepth;
            } else if (parenDepth == 0 && braceDepth == 0 && bracketDepth == 0 &&
                       (token.text == ";" || token.text == ",")) {
                if (token.text == ";") {
                    after = j + 1;
                    for (auto& item : parsed) {
                        out.push_back(std::move(item));
                    }
                    return true;
                }
                i = j + 1;
                finished = true;
                break;
            }
        }
        if (!finished) {
            return false;
        }
    }
}

std::string NormalizedRpcParamType(const std::vector<Tok>& toks, size_t begin, size_t end) {
    size_t valueEnd = end;
    int depth = 0;
    for (size_t i = begin; i < end; ++i) {
        const Tok& token = toks[i];
        if (token.kind != TokKind::Punct) {
            continue;
        }
        if (token.text == "(" || token.text == "{" || token.text == "[") {
            ++depth;
        } else if (token.text == ")" || token.text == "}" || token.text == "]") {
            if (depth > 0) --depth;
        } else if (depth == 0 && token.text == "=") {
            valueEnd = i;
            break;
        }
    }
    if (begin >= valueEnd) {
        return {};
    }
    // Parameter name is the last identifier before a default argument.
    size_t nameIndex = valueEnd;
    for (size_t i = valueEnd; i > begin; --i) {
        const Tok& token = toks[i - 1];
        if (token.kind == TokKind::Ident) {
            nameIndex = i - 1;
            break;
        }
        if (token.kind == TokKind::Punct && token.text != "&" && token.text != "&&" &&
            token.text != "]") {
            return {};
        }
    }
    if (nameIndex >= valueEnd) {
        return {};
    }
    std::string typeText;
    bool attached = false;
    for (size_t i = begin; i < nameIndex; ++i) {
        const Tok& token = toks[i];
        if (token.kind == TokKind::Ident) {
            if (token.text == "const" || token.text == "volatile" ||
                token.text == "mutable" || token.text == "struct") {
                continue;
            }
            if (!typeText.empty() && !attached) {
                typeText.push_back(' ');
            }
            typeText += token.text;
            attached = false;
        } else if (token.kind == TokKind::Punct) {
            if (token.text == "&" || token.text == "&&") {
                continue;
            }
            if (token.text == "::") {
                typeText += "::";
                attached = true;
            } else if (token.text == "<" || token.text == "," || token.text == ">" ||
                       token.text == "*") {
                if (token.text == "<" || token.text == ",") {
                    typeText += token.text;
                    if (token.text == ",") {
                        typeText.push_back(' ');
                    }
                } else if (token.text == ">") {
                    typeText += ">";
                } else {
                    if (!typeText.empty() && !attached) typeText.push_back(' ');
                    typeText += token.text;
                    attached = false;
                }
            } else {
                typeText += token.text;
            }
        } else if (token.kind == TokKind::Number) {
            if (!typeText.empty() && !attached) typeText.push_back(' ');
            typeText += token.text;
            attached = false;
        }
    }
    return typeText;
}

bool TryParseRpcDeclaration(const std::vector<Tok>& toks, size_t begin, size_t end,
                            const std::string& marker, ScriptRpcInfo& out, size_t& after) {
    ScriptRpcKind kind = ScriptRpcKind::Server;
    if (marker == "IE_CLIENT_RPC") {
        kind = ScriptRpcKind::Client;
    } else if (marker == "IE_TARGET_RPC") {
        kind = ScriptRpcKind::Target;
    }
    size_t open = begin + 1;
    while (open < end) {
        if (toks[open].kind == TokKind::Punct && toks[open].text == "(") {
            break;
        }
        if (toks[open].kind == TokKind::Punct &&
            (toks[open].text == ";" || toks[open].text == "{")) {
            return false;
        }
        ++open;
    }
    if (open >= end || open == begin + 1 ||
        toks[open - 1].kind != TokKind::Ident) {
        return false;
    }
    const size_t closeAfter = SkipBalanced(toks, open, end, "(", ")");
    if (closeAfter <= open + 1 || closeAfter > end || toks[closeAfter - 1].text != ")") {
        return false;
    }
    ScriptRpcInfo info;
    info.name = toks[open - 1].text;
    info.kind = kind;
    // Split the parameter list by top-level commas.
    size_t paramBegin = open + 1;
    int angleDepth = 0;
    int parenDepth = 0;
    int braceDepth = 0;
    int bracketDepth = 0;
    auto addParam = [&](size_t pBegin, size_t pEnd) {
        if (pBegin >= pEnd) {
            return;
        }
        if (pEnd == pBegin + 1 && toks[pBegin].kind == TokKind::Ident &&
            toks[pBegin].text == "void") {
            return;
        }
        const std::string type = NormalizedRpcParamType(toks, pBegin, pEnd);
        if (!type.empty()) {
            info.paramTypes.push_back(type);
        }
    };
    for (size_t i = open + 1; i < closeAfter - 1; ++i) {
        const Tok& token = toks[i];
        if (token.kind == TokKind::Punct) {
            if (token.text == "<") ++angleDepth;
            else if (token.text == ">" && angleDepth > 0) --angleDepth;
            else if (token.text == "(") ++parenDepth;
            else if (token.text == ")" && parenDepth > 0) --parenDepth;
            else if (token.text == "{") ++braceDepth;
            else if (token.text == "}" && braceDepth > 0) --braceDepth;
            else if (token.text == "[") ++bracketDepth;
            else if (token.text == "]" && bracketDepth > 0) --bracketDepth;
            else if (token.text == "," && angleDepth == 0 && parenDepth == 0 &&
                     braceDepth == 0 && bracketDepth == 0) {
                addParam(paramBegin, i);
                paramBegin = i + 1;
            }
        }
    }
    addParam(paramBegin, closeAfter - 1);
    out = std::move(info);
    after = SkipClassMember(toks, begin, end);
    if (after <= begin) {
        after = closeAfter;
    }
    return true;
}

size_t SkipBalanced(const std::vector<Tok>& toks, size_t openIndex, size_t end,
                    const char* openToken, const char* closeToken) {
    int depth = 0;
    for (size_t i = openIndex; i < end; ++i) {
        if (toks[i].kind != TokKind::Punct) {
            continue;
        }
        if (toks[i].text == openToken) {
            ++depth;
        } else if (toks[i].text == closeToken) {
            --depth;
            if (depth == 0) {
                return i + 1;
            }
        }
    }
    return end;
}

// C++11 attributes (`[[maybe_unused]]`) may sit before/after a member
// declarator. Tokenization splits the two '[' into separate tokens, so a
// plain balanced-bracket skip covers nested attributes as well.
size_t SkipAttributes(const std::vector<Tok>& toks, size_t i, size_t end) {
    while (i + 1 < end && toks[i].kind == TokKind::Punct && toks[i].text == "[" &&
           toks[i + 1].kind == TokKind::Punct && toks[i + 1].text == "[") {
        const size_t after = SkipBalanced(toks, i, end, "[", "]");
        if (after <= i + 1) {
            return i;
        }
        i = after;
    }
    return i;
}

bool ParseFieldTypeAt(const std::vector<Tok>& toks, size_t& i, size_t end,
                      ScriptFieldType& type) {
    if (i >= end) {
        return false;
    }
    // A global-scope qualifier is valid on any qualified type name:
    // `::IE::Vector3`, `::std::int32_t`, `::size_t`, ...
    if (toks[i].kind == TokKind::Punct && toks[i].text == "::") {
        ++i;
        if (i >= end || toks[i].kind != TokKind::Ident) {
            return false;
        }
    } else if (toks[i].kind != TokKind::Ident) {
        return false;
    }
    const std::string& word = toks[i].text;
    if (word == "IE") {
        if (i + 2 < end && toks[i + 1].kind == TokKind::Punct &&
            toks[i + 1].text == "::" && toks[i + 2].kind == TokKind::Ident &&
            (toks[i + 2].text == "Vector2" || toks[i + 2].text == "Vector3" ||
             toks[i + 2].text == "Vector4" || toks[i + 2].text == "GameObject")) {
            if (toks[i + 2].text == "GameObject") {
                type = ScriptFieldType::GameObject;
            } else {
                type = toks[i + 2].text == "Vector2"
                           ? ScriptFieldType::Vector2
                           : (toks[i + 2].text == "Vector3" ? ScriptFieldType::Vector3
                                                            : ScriptFieldType::Vector4);
            }
            i += 3;
            return true;
        }
        return false;
    }
    const auto isIntAlias = [](const std::string& name) {
        return name == "int8_t" || name == "uint8_t" || name == "int16_t" ||
               name == "uint16_t" || name == "int32_t" || name == "uint32_t" ||
               name == "int64_t" || name == "uint64_t" || name == "intptr_t" ||
               name == "uintptr_t" || name == "ptrdiff_t" || name == "size_t" ||
               name == "intmax_t" || name == "uintmax_t";
    };
    if (word == "std") {
        if (i + 2 >= end || toks[i + 1].kind != TokKind::Punct ||
            toks[i + 1].text != "::" || toks[i + 2].kind != TokKind::Ident) {
            return false;
        }
        const std::string& alias = toks[i + 2].text;
        if (alias == "float_t" || alias == "double_t") {
            type = ScriptFieldType::Float;
            i += 3;
            return true;
        }
        if (alias == "string") {
            type = ScriptFieldType::String;
            i += 3;
            return true;
        }
        if (!isIntAlias(alias)) {
            return false;
        }
        type = ScriptFieldType::Int;
        i += 3;
        return true;
    }
    if (isIntAlias(word)) {
        type = ScriptFieldType::Int;
        ++i;
        return true;
    }
    if (word == "Vector2" || word == "Vector3" || word == "Vector4") {
        type = word == "Vector2" ? ScriptFieldType::Vector2
                                 : (word == "Vector3" ? ScriptFieldType::Vector3
                                                      : ScriptFieldType::Vector4);
    } else if (word == "GameObject") {
        type = ScriptFieldType::GameObject;
    } else if (word == "float" || word == "double") {
        type = ScriptFieldType::Float;
    } else if (word == "bool") {
        type = ScriptFieldType::Bool;
    } else if (word == "int" || word == "short" || word == "long" ||
               word == "signed" || word == "unsigned") {
        // Built-in integer specifier sequences: int, unsigned, long long,
        // signed short int, unsigned long long int, ...  All map to the
        // single Int parameter type; the generated setter casts to the
        // member's real declared type (see GenerateGlueSource), so widths and
        // signedness are preserved by the C++ compiler.
        size_t j = i;
        const bool hasSign =
            toks[j].text == "signed" || toks[j].text == "unsigned";
        if (hasSign) {
            ++j;
        }
        if (j < end && toks[j].kind == TokKind::Ident) {
            const std::string& specifier = toks[j].text;
            if (specifier == "short") {
                ++j;
                if (j < end && toks[j].kind == TokKind::Ident &&
                    toks[j].text == "int") {
                    ++j;
                }
            } else if (specifier == "long") {
                ++j;
                if (j < end && toks[j].kind == TokKind::Ident &&
                    toks[j].text == "long") {
                    ++j;
                }
                if (j < end && toks[j].kind == TokKind::Ident &&
                    toks[j].text == "int") {
                    ++j;
                }
            } else if (specifier == "int") {
                ++j;
            } else if (!hasSign) {
                return false;
            }
        }
        type = ScriptFieldType::Int;
        i = j;
        return true;
    } else {
        return false;
    }
    ++i;
    return true;
}

// Direct-initialized members such as `float speed(5.0f);` are valid C++ but
// their `(...)` looks exactly like a member function parameter list. Only
// accept the form when the contents are a literal constant (numbers, signs,
// true/false, or a Vector3 direction constant) and nothing that could be a
// parameter type/name. This keeps `float GetSpeed() const;` out of the field
// list while still accepting the normal direct-initializer spelling.
bool LooksLikeConstantInitializer(const std::vector<Tok>& toks, size_t begin, size_t end,
                                  ScriptFieldType type) {
    if (begin >= end) {
        return false;
    }
    const ParsedValue parsed = ParseInitializer(toks, begin, end, type);
    if (!parsed.any) {
        return false;
    }
    for (size_t i = begin; i < end; ++i) {
        if (toks[i].kind != TokKind::Ident) {
            continue;
        }
        if (type == ScriptFieldType::Vector3) {
            ParsedValue constant;
            if (IsVectorConstant(toks[i].text, constant)) {
                continue;
            }
            return false;
        }
        if (toks[i].text == "true" || toks[i].text == "false") {
            continue;
        }
        return false;
    }
    return true;
}

// Parses one public data-member declaration starting at `begin`:
//
//   [mutable|volatile|alignas(..)|[[attr]]] <type>
//       name [= init | {init} | (init)]  [, name2 [= init] ...] ;
//
// On success `after` is the index just past the terminating ';' and `out`
// receives every declarator of the declaration (C++ allows `float a = 1, b;`
// in one declaration). Returns false for anything that is not a plain
// editable instance field: functions, typedefs, nested types, static/const
// members, pointers/references/arrays and unsupported types. The caller then
// skips the whole member with SkipClassMember().
bool TryParsePublicFieldDeclaration(const std::vector<Tok>& toks, size_t begin, size_t end,
                                    std::vector<ScriptFieldInfo>& out, size_t& after,
                                    bool* hasFieldMarker = nullptr) {
    size_t i = begin;
    bool annotated = false;
    for (;;) {
        const size_t before = i;
        i = SkipAttributes(toks, i, end);
        if (i < end && toks[i].kind == TokKind::Ident) {
            if (toks[i].text == "IE_FIELD") {
                annotated = true;
                ++i;
            } else if (toks[i].text == "mutable" || toks[i].text == "volatile") {
                ++i;
            } else if (toks[i].text == "alignas" && i + 1 < end &&
                       toks[i + 1].text == "(") {
                i = SkipBalanced(toks, i + 1, end, "(", ")");
            }
        }
        if (i == before) {
            break;
        }
    }
    if (hasFieldMarker != nullptr) {
        *hasFieldMarker = annotated;
    }

    ScriptFieldType type = ScriptFieldType::Float;
    if (!ParseFieldTypeAt(toks, i, end, type)) {
        return false;
    }

    std::vector<ScriptFieldInfo> parsed;
    const auto commit = [&]() {
        for (ScriptFieldInfo& field : parsed) {
            out.push_back(std::move(field));
        }
    };
    // Skips one declarator we don't expose (pointer/reference/array/bit-field)
    // while still accepting plain parameters from the same declaration, e.g.
    // `float speed = 1.0f, *alias = nullptr;`. Returns 1 when the ';' ended the
    // whole statement (with the supported fields committed), 0 when the next
    // declarator starts after a ',', and -1 when this is not a field
    // declaration we should touch (a function body or the class end).
    const auto skipUnsupportedDeclarator = [&](size_t from) -> int {
        int parenDepth = 0;
        int bracketDepth = 0;
        bool sawAssignment = false;
        for (size_t j = from; j < end; ++j) {
            const Tok& token = toks[j];
            if (token.kind != TokKind::Punct) {
                continue;
            }
            if (token.text == "(") {
                ++parenDepth;
            } else if (token.text == ")") {
                if (parenDepth > 0) {
                    --parenDepth;
                }
            } else if (token.text == "[") {
                ++bracketDepth;
            } else if (token.text == "]") {
                if (bracketDepth > 0) {
                    --bracketDepth;
                }
            } else if (parenDepth == 0 && bracketDepth == 0) {
                if (token.text == ",") {
                    i = j + 1;
                    return 0;
                }
                if (token.text == ";") {
                    after = j + 1;
                    commit();
                    return 1;
                }
                if (token.text == "=") {
                    sawAssignment = true;
                    continue;
                }
                if (token.text == "{") {
                    if (!sawAssignment) {
                        return -1;
                    }
                    // An initializer such as `int indices[3] = {0, 1, 2}`.
                    const size_t close = SkipBalanced(toks, j, end, "{", "}");
                    if (close >= end) {
                        return -1;
                    }
                    j = close - 1; // the loop's ++j lands after the '}'
                }
            }
        }
        return -1;
    };
    for (;;) {
        i = SkipAttributes(toks, i, end);
        if (i >= end) {
            return false;
        }
        if (toks[i].kind != TokKind::Ident) {
            const bool pointerLike =
                toks[i].kind == TokKind::Punct &&
                (toks[i].text == "*" || toks[i].text == "&" || toks[i].text == "[" ||
                 toks[i].text == "(");
            if (pointerLike) {
                const int skipped = skipUnsupportedDeclarator(i);
                if (skipped == 1) {
                    return true;
                }
                if (skipped == 0) {
                    continue;
                }
            }
            return false;
        }
        ScriptFieldInfo field;
        field.name = toks[i].text;
        field.type = type;
        if (type == ScriptFieldType::GameObject) {
            field.defaultValues[0] = -1.0f;
        }
        ++i;
        i = SkipAttributes(toks, i, end);
        if (i >= end || toks[i].kind != TokKind::Punct) {
            return false;
        }
        if (toks[i].text == "[" || toks[i].text == ":") {
            const int skipped = skipUnsupportedDeclarator(i);
            if (skipped == 1) {
                return true;
            }
            if (skipped == 0) {
                continue;
            }
            return false;
        }

        if (toks[i].text == ";") {
            parsed.push_back(std::move(field));
            after = i + 1;
            commit();
            return true;
        }
        if (toks[i].text == ",") {
            parsed.push_back(std::move(field));
            ++i;
            continue;
        }
        if (toks[i].text == "=") {
            const size_t valueBegin = i + 1;
            size_t j = valueBegin;
            int parenDepth = 0;
            int bracketDepth = 0;
            int braceDepth = 0;
            for (; j < end; ++j) {
                const Tok& token = toks[j];
                if (token.kind != TokKind::Punct) {
                    continue;
                }
                if (token.text == "(") {
                    ++parenDepth;
                } else if (token.text == ")") {
                    if (parenDepth > 0) {
                        --parenDepth;
                    }
                } else if (token.text == "[") {
                    ++bracketDepth;
                } else if (token.text == "]") {
                    if (bracketDepth > 0) {
                        --bracketDepth;
                    }
                } else if (token.text == "{") {
                    ++braceDepth;
                } else if (token.text == "}") {
                    if (braceDepth > 0) {
                        --braceDepth;
                    }
                } else if (parenDepth == 0 && bracketDepth == 0 && braceDepth == 0 &&
                           (token.text == "," || token.text == ";")) {
                    break;
                }
            }
            const ParsedValue value = ParseInitializer(toks, valueBegin, j, type);
            if (type != ScriptFieldType::GameObject || value.any) {
                for (int k = 0; k < 4; ++k) {
                    field.defaultValues[k] = value.values[k];
                }
            }
            field.defaultString = value.text;
            parsed.push_back(std::move(field));
            if (j >= end) {
                after = end;
                commit();
                return true;
            }
            if (toks[j].text == ";") {
                after = j + 1;
                commit();
                return true;
            }
            i = j + 1; // another declarator after ','
            continue;
        }
        if (toks[i].text == "{" || toks[i].text == "(") {
            const char* openToken = toks[i].text == "{" ? "{" : "(";
            const char* closeToken = toks[i].text == "{" ? "}" : ")";
            const size_t close = SkipBalanced(toks, i, end, openToken, closeToken);
            if (close <= i + 1 || close >= end) {
                return false;
            }
            if (toks[i].text == "(" &&
                !LooksLikeConstantInitializer(toks, i + 1, close - 1, type)) {
                return false;
            }
            const ParsedValue value = ParseInitializer(toks, i + 1, close - 1, type);
            if (type != ScriptFieldType::GameObject || value.any) {
                for (int k = 0; k < 4; ++k) {
                    field.defaultValues[k] = value.values[k];
                }
            }
            field.defaultString = value.text;
            parsed.push_back(std::move(field));
            if (toks[close].text == ";") {
                after = close + 1;
                commit();
                return true;
            }
            if (toks[close].text == ",") {
                i = close + 1;
                continue;
            }
            return false;
        }
        // Pointers, references, arrays, bit-fields and anything else are not
        // editable scalar parameters of the script ABI.
        return false;
    }
}

// Skips one non-field class member (function declaration/definition, typedef,
// nested type, access label, ...) without walking into its body. A function
// definition ends at the '}' closing its body; a declaration ends at ';'.
size_t SkipClassMember(const std::vector<Tok>& toks, size_t start, size_t end) {
    int parenDepth = 0;
    int bracketDepth = 0;
    for (size_t i = start; i < end; ++i) {
        const Tok& token = toks[i];
        if (token.kind != TokKind::Punct) {
            continue;
        }
        if (token.text == "(") {
            ++parenDepth;
        } else if (token.text == ")") {
            if (parenDepth > 0) {
                --parenDepth;
            }
        } else if (token.text == "[") {
            ++bracketDepth;
        } else if (token.text == "]") {
            if (bracketDepth > 0) {
                --bracketDepth;
            }
        } else if (parenDepth == 0 && bracketDepth == 0) {
            if (token.text == ";") {
                return i + 1;
            }
            if (token.text == "{") {
                const size_t after = SkipBalanced(toks, i, end, "{", "}");
                if (after >= end) {
                    return end;
                }
                // `struct Inner { ... };` / `enum { ... };` include the ';'.
                if (toks[after].kind == TokKind::Punct && toks[after].text == ";") {
                    return after + 1;
                }
                // A function body usually has no ';' after it. An initializer
                // brace opened by a declaration we don't expose still has its
                // own ';' after the '}', which the next iteration consumes.
                return after;
            }
        }
    }
    return end;
}

void ParseComponentBody(const std::vector<Tok>& toks, size_t bodyBegin, size_t bodyEnd,
                        bool defaultPublic, bool isNetworkBehaviour,
                        const std::string& className,
                        const std::string& relativePath,
                        std::vector<ScriptClassInfo>& classes,
                        std::vector<std::string>* errors) {
    ScriptClassInfo info;
    info.name = className;
    info.sourcePath = relativePath;
    info.isNetworkBehaviour = isNetworkBehaviour;

    enum class Access { Private, Protected, Public };
    Access access = defaultPublic ? Access::Public : Access::Private;
    std::vector<ScriptFieldInfo> allFields;
    std::vector<ScriptFieldInfo> markedFields;
    // A class that uses IE_FIELD at least once is explicit: only its marked
    // public fields become parameters. Classes without the marker keep the
    // legacy auto-discovery rule so existing scripts continue to work.
    bool explicitFields = false;
    size_t i = bodyBegin;
    while (i < bodyEnd) {
        const Tok& token = toks[i];
        if (token.kind == TokKind::Punct && token.text == ";") {
            ++i;
            continue;
        }
        if (token.kind == TokKind::Ident) {
            const std::string& word = token.text;
            const bool isAccessWord =
                word == "public" || word == "private" || word == "protected";
            if (isAccessWord && i + 1 < bodyEnd && toks[i + 1].kind == TokKind::Punct &&
                toks[i + 1].text == ":") {
                access = word == "public"
                             ? Access::Public
                             : (word == "protected" ? Access::Protected : Access::Private);
                i += 2;
                continue;
            }
        }
        if (token.kind == TokKind::Ident &&
            (token.text == "IE_SERVER_RPC" || token.text == "IE_CLIENT_RPC" ||
             token.text == "IE_TARGET_RPC")) {
            ScriptRpcInfo rpc;
            size_t after = i + 1;
            if (TryParseRpcDeclaration(toks, i, bodyEnd, token.text, rpc, after)) {
                info.rpcs.push_back(std::move(rpc));
                i = std::max(after, i + 1);
                continue;
            }
            if (errors != nullptr) {
                errors->push_back(std::string(Tr("脚本 ")) + relativePath + Tr(" 的组件类 ") + className +
                                  Tr("：") + token.text +
                                  Tr(" 必须标记在形如 void Method(args...) 的成员函数前"));
            }
            i = std::max(SkipClassMember(toks, i, bodyEnd), i + 1);
            continue;
        }
        const bool startsWithFieldMarker =
            token.kind == TokKind::Ident && token.text == "IE_FIELD";
        if (startsWithFieldMarker && access != Access::Public) {
            if (errors != nullptr) {
                errors->push_back(std::string(Tr("脚本 ")) + relativePath + Tr(" 的组件类 ") + className +
                                  Tr("：IE_FIELD 只能用于 public 成员"));
            }
            i = std::max(SkipClassMember(toks, i, bodyEnd), i + 1);
            continue;
        }
        if (access == Access::Public) {
            {
                std::vector<ScriptNetworkVariableInfo> networkVariables;
                size_t networkAfter = i;
                if (TryParseNetworkVariableDeclaration(toks, i, bodyEnd, networkVariables,
                                                       networkAfter) &&
                    networkAfter > i) {
                    for (ScriptNetworkVariableInfo& variable : networkVariables) {
                        info.networkVariables.push_back(std::move(variable));
                    }
                    i = networkAfter;
                    continue;
                }
            }
            std::vector<ScriptFieldInfo> fields;
            size_t after = i;
            bool annotated = false;
            if (TryParsePublicFieldDeclaration(toks, i, bodyEnd, fields, after, &annotated) &&
                after > i) {
                if (annotated && fields.empty() && errors != nullptr) {
                    errors->push_back(
                        std::string(Tr("脚本 ")) + relativePath + Tr(" 的组件类 ") + className +
                        Tr("：IE_FIELD 只能标记受支持的 public 实例字段（float / double / int / "
                           "bool / IE::Vector2 / IE::Vector3 / IE::Vector4 / IE::GameObject / "
                           "std::string；不能是 static、const、指针、引用或数组）"));
                    i = after;
                    continue;
                }
                if (annotated) {
                    explicitFields = true;
                }
                for (ScriptFieldInfo& field : fields) {
                    if (annotated) {
                        markedFields.push_back(field);
                    }
                    allFields.push_back(std::move(field));
                }
                i = after;
                continue;
            }
            if (startsWithFieldMarker && errors != nullptr) {
                errors->push_back(
                    std::string(Tr("脚本 ")) + relativePath + Tr(" 的组件类 ") + className +
                    Tr("：IE_FIELD 只能标记受支持的 public 实例字段（float / double / int / "
                       "bool / IE::Vector2 / IE::Vector3 / IE::Vector4 / IE::GameObject / "
                       "std::string；不能是 static、const、指针、引用或数组）"));
            }
        }
        const size_t next = SkipClassMember(toks, i, bodyEnd);
        i = std::max(next, i + 1);
    }
    info.fields = explicitFields ? std::move(markedFields) : std::move(allFields);
    classes.push_back(std::move(info));
}

std::wstring Utf8ToWide(const std::string& text) {
    if (text.empty()) {
        return {};
    }
    const int size = MultiByteToWideChar(CP_UTF8, 0, text.data(),
                                         static_cast<int>(text.size()), nullptr, 0);
    std::wstring out(static_cast<size_t>(std::max(0, size)), L'\0');
    if (size > 0) {
        MultiByteToWideChar(CP_UTF8, 0, text.data(), static_cast<int>(text.size()),
                            out.data(), size);
    }
    return out;
}

std::string Utf8FromWide(const std::wstring& wide) {
    if (wide.empty()) {
        return {};
    }
    const int size = WideCharToMultiByte(CP_UTF8, 0, wide.data(),
                                         static_cast<int>(wide.size()), nullptr, 0,
                                         nullptr, nullptr);
    std::string out(static_cast<size_t>(std::max(0, size)), '\0');
    if (size > 0) {
        WideCharToMultiByte(CP_UTF8, 0, wide.data(), static_cast<int>(wide.size()),
                            out.data(), size, nullptr, nullptr);
    }
    return out;
}

std::string CodePageToUtf8(const std::string& bytes, unsigned int codePage) {
    if (bytes.empty()) {
        return {};
    }
    const int wideSize = MultiByteToWideChar(codePage, 0, bytes.data(),
                                             static_cast<int>(bytes.size()), nullptr, 0);
    if (wideSize <= 0) {
        return bytes;
    }
    std::wstring wide(static_cast<size_t>(wideSize), L'\0');
    MultiByteToWideChar(codePage, 0, bytes.data(), static_cast<int>(bytes.size()),
                        wide.data(), wideSize);
    return Utf8FromWide(wide);
}

std::string TrimText(const std::string& text) {
    size_t a = 0;
    size_t b = text.size();
    while (a < b && std::isspace(static_cast<unsigned char>(text[a])) != 0) {
        ++a;
    }
    while (b > a && std::isspace(static_cast<unsigned char>(text[b - 1])) != 0) {
        --b;
    }
    return text.substr(a, b - a);
}

std::string LowerAscii(std::string text) {
    for (char& c : text) {
        c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    }
    return text;
}

bool RunProcessCapture(const std::wstring& application, std::wstring commandLine,
                       const std::filesystem::path& cwd, std::string* output,
                       DWORD* exitCode) {
    if (output) {
        output->clear();
    }
    if (exitCode) {
        *exitCode = 1;
    }
    SECURITY_ATTRIBUTES sa{};
    sa.nLength = sizeof(sa);
    sa.bInheritHandle = TRUE;
    HANDLE readPipe = nullptr;
    HANDLE writePipe = nullptr;
    if (!CreatePipe(&readPipe, &writePipe, &sa, 0)) {
        return false;
    }
    SetHandleInformation(readPipe, HANDLE_FLAG_INHERIT, 0);
    HANDLE nul = CreateFileW(L"NUL", GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE,
                             &sa, OPEN_EXISTING, 0, nullptr);
    STARTUPINFOW si{};
    si.cb = sizeof(si);
    si.dwFlags = STARTF_USESTDHANDLES | STARTF_USESHOWWINDOW;
    si.wShowWindow = SW_HIDE;
    si.hStdInput = nul != INVALID_HANDLE_VALUE ? nul : nullptr;
    si.hStdOutput = writePipe;
    si.hStdError = writePipe;
    PROCESS_INFORMATION pi{};
    std::wstring mutableCommand = commandLine;
    const std::filesystem::path cwdAbs = std::filesystem::absolute(cwd);
    const BOOL ok = CreateProcessW(application.empty() ? nullptr : application.c_str(),
                                   mutableCommand.data(), nullptr, nullptr, TRUE,
                                   CREATE_NO_WINDOW | CREATE_UNICODE_ENVIRONMENT,
                                   nullptr, cwdAbs.c_str(), &si, &pi);
    CloseHandle(writePipe);
    if (nul != INVALID_HANDLE_VALUE) {
        CloseHandle(nul);
    }
    if (!ok) {
        CloseHandle(readPipe);
        return false;
    }
    std::string raw;
    char buffer[4096];
    DWORD read = 0;
    while (ReadFile(readPipe, buffer, sizeof(buffer), &read, nullptr) && read > 0) {
        raw.append(buffer, read);
    }
    CloseHandle(readPipe);
    WaitForSingleObject(pi.hProcess, INFINITE);
    DWORD code = 1;
    GetExitCodeProcess(pi.hProcess, &code);
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    if (exitCode) {
        *exitCode = code;
    }
    if (output) {
        *output = CodePageToUtf8(raw, GetOEMCP());
        if (output->find('\xEF') == std::string::npos &&
            output->find("error") == std::string::npos &&
            output->find("warning") == std::string::npos) {
            const std::string alt = CodePageToUtf8(raw, CP_UTF8);
            if (!alt.empty()) {
                *output = alt;
            }
        }
    }
    return true;
}

std::wstring QuoteArg(const std::wstring& value) {
    return L"\"" + value + L"\"";
}

std::string EscapeCppString(const std::string& text) {
    std::string out;
    for (char c : text) {
        if (c == '\\' || c == '"') {
            out.push_back('\\');
            out.push_back(c);
        } else if (c == '\n') {
            out += "\\n";
        } else {
            out.push_back(c);
        }
    }
    return out;
}

std::string PathWithForwardSlashes(const std::filesystem::path& path) {
    return Utf8FromWide(std::filesystem::absolute(path).generic_wstring());
}

std::filesystem::path RuntimeHeaderPath() {
    const std::filesystem::path fromDefine =
        std::filesystem::path(Utf8ToWide(INTRO_SOURCE_DIR)) / L"src" / L"script" /
        L"runtime" / L"IE.h";
    if (std::filesystem::is_regular_file(fromDefine)) {
        return fromDefine;
    }
    // Fallback: the runtime header next to a packaged EXE. Keep the historical
    // src/runtime location working for existing project folder packages, then
    // check the refactored source layout.
    const std::filesystem::path legacy = std::filesystem::current_path() / L"src" /
                                          L"runtime" / L"IE.h";
    if (std::filesystem::is_regular_file(legacy)) {
        return legacy;
    }
    return std::filesystem::current_path() / L"src" / L"script" / L"runtime" /
           L"IE.h";
}

// Two independent 64-bit FNV-1a streams give a fast, deterministic 128-bit
// fingerprint for the script build cache. This is cache invalidation rather
// than a security boundary, so a cryptographic hash would only add cost.
class BuildFingerprint {
public:
    void Update(const void* data, size_t size) {
        const auto* bytes = static_cast<const unsigned char*>(data);
        for (size_t i = 0; i < size; ++i) {
            first_ = (first_ ^ bytes[i]) * 1099511628211ULL;
            second_ = (second_ ^ bytes[i]) * 14029467366897019727ULL;
        }
        length_ += static_cast<uint64_t>(size);
    }
    void Update(const std::string& text) { Update(text.data(), text.size()); }
    std::string Hex() const {
        static const char* digits = "0123456789abcdef";
        std::string out;
        out.reserve(40);
        const auto append = [&](uint64_t value) {
            for (int shift = 60; shift >= 0; shift -= 4) {
                out.push_back(digits[(value >> shift) & 0xFULL]);
            }
        };
        append(first_);
        append(second_);
        append(length_);
        return out;
    }

private:
    uint64_t first_ = 1469598103934665603ULL;
    uint64_t second_ = 1469598103934684983ULL;
    uint64_t length_ = 0;
};

void FingerprintFileContents(BuildFingerprint& fingerprint,
                             const std::filesystem::path& path) {
    std::ifstream input(path, std::ios::binary);
    if (!input) {
        fingerprint.Update("<unreadable>");
        return;
    }
    std::vector<char> buffer(64 * 1024);
    while (input) {
        input.read(buffer.data(), static_cast<std::streamsize>(buffer.size()));
        const std::streamsize count = input.gcount();
        if (count > 0) {
            fingerprint.Update(buffer.data(), static_cast<size_t>(count));
        }
    }
}

std::string ScriptBuildFingerprint(const std::filesystem::path& root,
                                   const std::filesystem::path& buildDir,
                                   const std::string& glueSource) {
    BuildFingerprint fingerprint;
    // Bump this tag whenever the generated glue or the compiler command line
    // changes in a way that is not already reflected in the hashed inputs.
    fingerprint.Update("intro-script-build-cache-v2\n");
    fingerprint.Update("cl /nologo /std:c++17 /EHsc /utf-8 /W4 /LD /O2 /MT\n");

    const std::filesystem::path runtimeHeader = RuntimeHeaderPath();
    fingerprint.Update(PathWithForwardSlashes(runtimeHeader));
    fingerprint.Update("\n");
    FingerprintFileContents(fingerprint, runtimeHeader);
    fingerprint.Update("\n<glue>\n");
    fingerprint.Update(glueSource);

    // Any project file (scripts, helper headers, scenes, materials, assets or
    // project.intro) participates in the key. Build outputs and editor/VCS
    // state live under excluded directories so running the game never
    // invalidates its own cache.
    std::vector<std::filesystem::path> files;
    const auto excludedDirectory = [&](const std::filesystem::path& path) {
        const std::string name = Utf8FromWide(path.filename().wstring());
        return name == ".intro_build" || name == ".git" || name == ".vs" ||
               name == "build";
    };
    std::error_code ec;
    std::filesystem::recursive_directory_iterator it(
        root, std::filesystem::directory_options::skip_permission_denied, ec);
    const std::filesystem::recursive_directory_iterator end;
    while (!ec && it != end) {
        const std::filesystem::directory_entry& entry = *it;
        const std::filesystem::path path = entry.path();
        if (path == buildDir) {
            it.disable_recursion_pending();
        } else if (entry.is_directory(ec)) {
            if (excludedDirectory(path)) {
                it.disable_recursion_pending();
            }
        } else if (entry.is_regular_file(ec)) {
            files.push_back(path);
        }
        it.increment(ec);
    }
    std::sort(files.begin(), files.end(),
              [&](const std::filesystem::path& a, const std::filesystem::path& b) {
                  return a.lexically_relative(root).generic_u16string() <
                         b.lexically_relative(root).generic_u16string();
              });
    for (const std::filesystem::path& file : files) {
        fingerprint.Update("\n<file>");
        fingerprint.Update(PathWithForwardSlashes(file));
        fingerprint.Update("\n");
        FingerprintFileContents(fingerprint, file);
    }
    return fingerprint.Hex();
}

std::string ReadSmallTextFile(const std::filesystem::path& path) {
    std::ifstream input(path, std::ios::binary);
    if (!input) {
        return {};
    }
    std::ostringstream buffer;
    buffer << input.rdbuf();
    return buffer.str();
}

std::string NormalizeDiagnostic(std::string line, const std::string& projectRoot) {
    if (!projectRoot.empty()) {
        size_t pos = 0;
        while ((pos = line.find(projectRoot, pos)) != std::string::npos) {
            line.erase(pos, projectRoot.size());
            // Diagnostics use forward slashes and may place a separator
            // between the project root and Assets/...; drop that separator so
            // the reported path is the project-relative one the UI expects.
            if (pos < line.size() && (line[pos] == '/' || line[pos] == '\\')) {
                line.erase(pos, 1);
            }
        }
    }
    for (char& c : line) {
        if (c == '\\') {
            c = '/';
        }
        if (c == '\r' || c == '\n' || c == '\t') {
            c = ' ';
        }
    }
    return TrimText(line);
}

// ---------------------------------------------------------------------------
// Glue source generation
// ---------------------------------------------------------------------------

// C++ requires a semicolon after a class definition. Example component code
// pasted from documentation often ends at the class's closing brace, so add
// the missing ';' in the glue copy only. The original source is never edited,
// and inserting on the same line keeps every diagnostic line number intact.
std::string EnsureComponentClassSemicolons(const std::string& source) {
    const std::vector<Tok> toks = Tokenize(source);
    std::vector<size_t> insertAt;
    for (size_t i = 0; i + 2 < toks.size(); ++i) {
        if (toks[i].kind != TokKind::Ident || toks[i].text != "class" ||
            toks[i + 1].kind != TokKind::Ident) {
            continue;
        }
        size_t j = i + 2;
        if (j < toks.size() && toks[j].kind == TokKind::Ident && toks[j].text == "final") {
            ++j;
        }
        if (j >= toks.size() || toks[j].text != ":") {
            continue;
        }
        bool derivesComponent = false;
        size_t brace = toks.size();
        while (++j < toks.size()) {
            if (toks[j].kind == TokKind::Punct && toks[j].text == "{") {
                brace = j;
                break;
            }
            if (toks[j].kind == TokKind::Punct && toks[j].text == ";") {
                break;
            }
            if (toks[j].kind == TokKind::Ident &&
                (toks[j].text == "Component" || toks[j].text == "NetworkBehaviour")) {
                derivesComponent = true;
            }
        }
        if (!derivesComponent || brace >= toks.size()) {
            continue;
        }
        const size_t close = MatchBrace(toks, brace);
        if (close > toks.size()) {
            continue;
        }
        if (close < toks.size() && toks[close].kind == TokKind::Punct &&
            toks[close].text == ";") {
            i = close;
            continue;
        }
        insertAt.push_back(toks[close - 1].end);
        i = close - 1;
    }
    if (insertAt.empty()) {
        return source;
    }
    std::sort(insertAt.begin(), insertAt.end());
    insertAt.erase(std::unique(insertAt.begin(), insertAt.end()), insertAt.end());
    std::string out = source;
    for (auto it = insertAt.rbegin(); it != insertAt.rend(); ++it) {
        out.insert(*it, 1, ';');
    }
    return out;
}

std::string GenerateGlueSource(const std::vector<ScriptClassInfo>& classes,
                               const std::vector<std::string>& absoluteScripts,
                               bool webExports = false) {
    std::ostringstream out;
    const std::string ieHeader = PathWithForwardSlashes(RuntimeHeaderPath());
    out << "// Generated by Intro Engine - do not edit.\n";
    out << "#include \"" << EscapeCppString(ieHeader) << "\"\n";
    // Register a stable type key for every script component class before the
    // user code (which may call GetComponent<T> / GetComponents<T>) is
    // compiled. The forward declaration is enough for the trait specialization;
    // the component type itself is defined by the user's class below.
    {
        std::vector<std::string> typeKeyClasses;
        for (const ScriptClassInfo& cls : classes) {
            if (std::find(typeKeyClasses.begin(), typeKeyClasses.end(), cls.name) ==
                typeKeyClasses.end()) {
                typeKeyClasses.push_back(cls.name);
            }
        }
        for (const std::string& name : typeKeyClasses) {
            out << "class " << name << ";\n";
        }
        if (!typeKeyClasses.empty()) {
            out << "namespace IE { namespace Detail {\n";
            for (const std::string& name : typeKeyClasses) {
                out << "template <> struct ComponentTypeName<" << name
                    << "> { static const char* Get() { return \"" << EscapeCppString(name)
                    << "\"; } };\n";
            }
            out << "} } // namespace IE::Detail\n";
        }
        out << "\n";
    }
    for (const std::string& script : absoluteScripts) {
        std::ifstream input(std::filesystem::path(Utf8ToWide(script)), std::ios::binary);
        std::string source((std::istreambuf_iterator<char>(input)),
                           std::istreambuf_iterator<char>());
        out << "#line 1 \"" << EscapeCppString(script) << "\"\n";
        out << EnsureComponentClassSemicolons(source);
        if (!source.empty() && source.back() != '\n') {
            out << '\n';
        }
        // Keep diagnostics from the glue itself out of the user's source file.
        out << "#line 1 \"generated_components.cpp\"\n";
    }
    out << "\n";

    for (size_t c = 0; c < classes.size(); ++c) {
        const ScriptClassInfo& cls = classes[c];
        out << "static IE::Component* ie_create_" << c << "() { return new " << cls.name
            << "(); }\n";
        for (size_t f = 0; f < cls.fields.size(); ++f) {
            const ScriptFieldInfo& field = cls.fields[f];
            out << "static void ie_get_" << c << "_" << f
                << "(IE::Component* c, double* out) { auto* s = static_cast<" << cls.name
                << "*>(c);\n";
            switch (field.type) {
            case ScriptFieldType::Int:
                out << "    out[0] = static_cast<double>(s->" << field.name << ");\n";
                break;
            case ScriptFieldType::Bool:
                out << "    out[0] = s->" << field.name << " ? 1.0 : 0.0;\n";
                break;
            case ScriptFieldType::Vector3:
                out << "    out[0] = s->" << field.name << ".x; out[1] = s->" << field.name
                    << ".y; out[2] = s->" << field.name << ".z;\n";
                break;
            case ScriptFieldType::Vector2:
                out << "    out[0] = s->" << field.name << ".x; out[1] = s->" << field.name
                    << ".y;\n";
                break;
            case ScriptFieldType::Vector4:
                out << "    out[0] = s->" << field.name << ".x; out[1] = s->" << field.name
                    << ".y; out[2] = s->" << field.name << ".z; out[3] = s->" << field.name
                    << ".w;\n";
                break;
            case ScriptFieldType::GameObject:
                out << "    out[0] = static_cast<double>(s->" << field.name << ".Id());\n";
                break;
            case ScriptFieldType::String:
                out << "    (void)out;\n";
                break;
            case ScriptFieldType::Float:
            default:
                out << "    out[0] = s->" << field.name << ";\n";
                break;
            }
            out << "}\n";
            out << "static void ie_set_" << c << "_" << f
                << "(IE::Component* c, const double* in) { auto* s = static_cast<"
                << cls.name << "*>(c);\n";
            switch (field.type) {
            case ScriptFieldType::Int:
                out << "    s->" << field.name
                    << " = static_cast<std::remove_cv_t<decltype(s->" << field.name
                    << ")>>(in[0]);\n";
                break;
            case ScriptFieldType::Bool:
                out << "    s->" << field.name << " = in[0] != 0.0;\n";
                break;
            case ScriptFieldType::Vector3:
                out << "    s->" << field.name << ".x = static_cast<float>(in[0]); s->"
                    << field.name << ".y = static_cast<float>(in[1]); s->" << field.name
                    << ".z = static_cast<float>(in[2]);\n";
                break;
            case ScriptFieldType::Vector2:
                out << "    s->" << field.name << ".x = static_cast<float>(in[0]); s->"
                    << field.name << ".y = static_cast<float>(in[1]);\n";
                break;
            case ScriptFieldType::Vector4:
                out << "    s->" << field.name << ".x = static_cast<float>(in[0]); s->"
                    << field.name << ".y = static_cast<float>(in[1]); s->" << field.name
                    << ".z = static_cast<float>(in[2]); s->" << field.name
                    << ".w = static_cast<float>(in[3]);\n";
                break;
            case ScriptFieldType::GameObject:
                out << "    s->" << field.name
                    << " = IE::GameObject(static_cast<int>(in[0]));\n";
                break;
            case ScriptFieldType::String:
                out << "    (void)in;\n";
                break;
            case ScriptFieldType::Float:
            default:
                out << "    s->" << field.name
                    << " = static_cast<std::remove_cv_t<decltype(s->" << field.name
                    << ")>>(in[0]);\n";
                break;
            }
            out << "}\n";
            if (field.type == ScriptFieldType::String) {
                out << "static const char* ie_getstr_" << c << "_" << f
                    << "(IE::Component* c) { auto* s = static_cast<" << cls.name
                    << "*>(c); return s->" << field.name << ".c_str(); }\n";
                out << "static void ie_setstr_" << c << "_" << f
                    << "(IE::Component* c, const char* v) { auto* s = static_cast<"
                    << cls.name << "*>(c); s->" << field.name << " = v ? v : \"\"; }\n";
            }
        }
        out << "\n";
    }

    // NetworkVariable + RPC glue for every class. Functions are emitted even
    // for ordinary components so the class tables stay uniform.
    for (size_t c = 0; c < classes.size(); ++c) {
        const ScriptClassInfo& cls = classes[c];
        for (size_t v = 0; v < cls.networkVariables.size(); ++v) {
            const ScriptNetworkVariableInfo& variable = cls.networkVariables[v];
            out << "static const char* ie_getnet_" << c << "_" << v
                << "(IE::Component* c, int* outSize) { auto* s = static_cast<" << cls.name
                << "*>(c);\n"
                << "    IE::Detail::ByteWriter w; w.Write(s->" << variable.name
                << ".Value);\n"
                << "    static thread_local std::string scratch; scratch.assign(w.Data(), "
                   "w.Size());\n"
                << "    if (outSize) *outSize = static_cast<int>(w.Size());\n"
                << "    return scratch.data();\n"
                << "}\n";
            out << "static void ie_setnet_" << c << "_" << v
                << "(IE::Component* c, const char* data, int size) { auto* s = static_cast<"
                << cls.name << "*>(c);\n"
                << "    IE::Detail::ByteReader r(data, size > 0 ? static_cast<std::size_t>(size) "
                   ": 0);\n"
                << "    using ValueType = std::remove_cv_t<std::remove_reference_t<decltype(s->"
                << variable.name << ".Value)>>;\n"
                << "    ValueType value = r.Read<ValueType>();\n"
                << "    if (!r.Ok()) return;\n"
                << "    s->" << variable.name << ".Value = value;\n"
                << "    s->" << variable.name << ".InvokeCallbacks();\n";
            if (cls.isNetworkBehaviour) {
                out << "    s->OnNetworkVariableChanged(\"" << EscapeCppString(variable.name)
                    << "\");\n";
            }
            out << "}\n";
        }
        out << "static void ie_callrpc_" << c
            << "(IE::Component* c, const char* method, const char* data, int size) {\n"
            << "    if (!c || !method) return;\n"
            << "    auto* s = static_cast<" << cls.name << "*>(c);\n";
        for (const ScriptRpcInfo& rpc : cls.rpcs) {
            out << "    if (IE::Detail::RpcNameEquals(method, \"" << EscapeCppString(rpc.name)
                << "\")) {\n"
                << "        IE::Detail::RpcReader r(data, size > 0 ? static_cast<std::size_t>(size) "
                   ": 0);\n";
            for (size_t p = 0; p < rpc.paramTypes.size(); ++p) {
                out << "        " << rpc.paramTypes[p] << " a" << p << " = r."
                    << "Read<" << rpc.paramTypes[p] << ">();\n";
            }
            out << "        if (!r.Ok()) return;\n"
                << "        s->" << rpc.name << "(";
            for (size_t p = 0; p < rpc.paramTypes.size(); ++p) {
                if (p > 0) out << ", ";
                out << "a" << p;
            }
            out << ");\n"
                << "        return;\n"
                << "    }\n";
        }
        out << "}\n";
        if (cls.isNetworkBehaviour) {
            out << "static void ie_netevent_" << c
                << "(IE::Component* c, int event, int a, int b, const char* text) {\n"
                << "    if (!c) return;\n"
                << "    auto* s = static_cast<" << cls.name << "*>(c);\n"
                << "    switch (event) {\n"
                << "    case 0: s->OnNetworkSpawn(); break;\n"
                << "    case 1: s->OnNetworkDespawn(); break;\n"
                << "    case 2: s->OnStartServer(); break;\n"
                << "    case 3: s->OnStartClient(); break;\n"
                << "    case 4: s->OnStopServer(); break;\n"
                << "    case 5: s->OnStopClient(); break;\n"
                << "    case 6: s->OnOwnershipChanged(a, b); break;\n"
                << "    case 7: s->OnServerStarted(); break;\n"
                << "    case 8: s->OnServerStopped(); break;\n"
                << "    case 9: s->OnClientConnected(a); break;\n"
                << "    case 10: s->OnClientDisconnected(a); break;\n"
                << "    case 11: s->OnConnectedToServer(); break;\n"
                << "    case 12: s->OnDisconnectedFromServer(); break;\n"
                << "    case 13: s->OnNetworkError(text); break;\n"
                << "    case 14: { float dt = 0.0f; std::memcpy(&dt, &a, sizeof(dt)); "
                   "s->OnNetworkTick(dt); break; }\n"
                << "    default: break;\n"
                << "    }\n"
                << "}\n";
        }
    }

    out << "namespace {\nstruct IE_GlueField { const char* name; int type; "
           "void (*get)(IE::Component*, double*); void (*set)(IE::Component*, const double*); "
           "const char* (*getString)(IE::Component*); "
           "void (*setString)(IE::Component*, const char*); };\n"
           "struct IE_GlueNetVar { const char* name; int type; "
           "const char* (*get)(IE::Component*, int*); "
           "void (*set)(IE::Component*, const char*, int); };\n"
           "struct IE_GlueRpc { const char* name; int kind; };\n"
           "struct IE_GlueClass { const char* name; const char* source; int fieldCount; "
           "const IE_GlueField* fields; IE::Component* (*create)(); int flags; int netVarCount; "
           "const IE_GlueNetVar* netVars; int rpcCount; const IE_GlueRpc* rpcs; };\n\n";
    for (size_t c = 0; c < classes.size(); ++c) {
        const ScriptClassInfo& cls = classes[c];
        if (cls.fields.empty()) {
            continue;
        }
        out << "static const IE_GlueField ie_fields_" << c << "[] = {\n";
        for (size_t f = 0; f < cls.fields.size(); ++f) {
            const bool isString = cls.fields[f].type == ScriptFieldType::String;
            out << "    {\"" << EscapeCppString(cls.fields[f].name) << "\", "
                << static_cast<int>(cls.fields[f].type) << ", &ie_get_" << c << "_" << f
                << ", &ie_set_" << c << "_" << f << ", "
                << (isString ? "&ie_getstr_" + std::to_string(c) + "_" + std::to_string(f)
                             : std::string("nullptr"))
                << ", "
                << (isString ? "&ie_setstr_" + std::to_string(c) + "_" + std::to_string(f)
                             : std::string("nullptr"))
                << "},\n";
        }
        out << "};\n";
    }
    for (size_t c = 0; c < classes.size(); ++c) {
        const ScriptClassInfo& cls = classes[c];
        if (!cls.networkVariables.empty()) {
            out << "static const IE_GlueNetVar ie_netvars_" << c << "[] = {\n";
            for (size_t v = 0; v < cls.networkVariables.size(); ++v) {
                out << "    {\"" << EscapeCppString(cls.networkVariables[v].name) << "\", "
                    << static_cast<int>(cls.networkVariables[v].type) << ", &ie_getnet_" << c
                    << "_" << v << ", &ie_setnet_" << c << "_" << v << "},\n";
            }
            out << "};\n";
        }
        if (!cls.rpcs.empty()) {
            out << "static const IE_GlueRpc ie_rpcs_" << c << "[] = {\n";
            for (const ScriptRpcInfo& rpc : cls.rpcs) {
                out << "    {\"" << EscapeCppString(rpc.name) << "\", "
                    << static_cast<int>(rpc.kind) << "},\n";
            }
            out << "};\n";
        }
    }
    out << "static const IE_GlueClass ie_classes[] = {\n";
    if (classes.empty()) {
        out << "    {\"\", \"\", 0, nullptr, nullptr, 0, 0, nullptr, 0, nullptr},\n";
    }
    for (size_t c = 0; c < classes.size(); ++c) {
        const ScriptClassInfo& cls = classes[c];
        out << "    {\"" << EscapeCppString(cls.name) << "\", \""
            << EscapeCppString(cls.sourcePath) << "\", " << cls.fields.size() << ", "
            << (cls.fields.empty() ? std::string("nullptr") : "ie_fields_" + std::to_string(c))
            << ", &ie_create_" << c << ", " << (cls.isNetworkBehaviour ? 1 : 0) << ", "
            << cls.networkVariables.size() << ", "
            << (cls.networkVariables.empty() ? std::string("nullptr")
                                             : "ie_netvars_" + std::to_string(c))
            << ", " << cls.rpcs.size() << ", "
            << (cls.rpcs.empty() ? std::string("nullptr") : "ie_rpcs_" + std::to_string(c))
            << "},\n";
    }
    out << "};\n";
    out << "const int ie_classCount = " << classes.size() << ";\n";
    out << "} // namespace\n\n";

    out << "static void ie_InitRuntime(bool (*getKey)(int)) { IE::Detail::g_getKey = getKey; }\n";
    out << "static void ie_SetDeltaTime(float dt) { IE::Detail::g_deltaTime = dt; IE::Time::deltaTime = dt; }\n";
    out << "static void ie_SetFPS(float fps) { IE::Detail::g_fps = fps; IE::Time::fps = fps; }\n";
    out << "static void ie_SetFixedInterval(float seconds) { IE::Detail::g_fixedInterval = seconds; "
           "IE::Time::fixedDeltaTime = seconds; }\n";
    out << "static void ie_SetFixedTime(float time) { IE::Detail::g_fixedTime = time; "
           "IE::Time::fixedTime = time; }\n";
    out << "static int ie_GetClassCount() { return ie_classCount; }\n";
    out << "static const char* ie_GetClassName(int index) { "
           "return index >= 0 && index < ie_classCount ? ie_classes[index].name : nullptr; }\n";
    out << "static int ie_GetFieldCount(int c) { "
           "return c >= 0 && c < ie_classCount ? ie_classes[c].fieldCount : 0; }\n";
    out << "static const char* ie_GetFieldName(int c, int f) { "
           "return c >= 0 && c < ie_classCount && f >= 0 && f < ie_classes[c].fieldCount "
           "? ie_classes[c].fields[f].name : nullptr; }\n";
    out << "static int ie_GetFieldType(int c, int f) { "
           "return c >= 0 && c < ie_classCount && f >= 0 && f < ie_classes[c].fieldCount "
           "? ie_classes[c].fields[f].type : 0; }\n";
    out << "static void ie_GetFieldValue(int c, IE::Component* comp, int f, double* out) { "
           "if (c >= 0 && c < ie_classCount && f >= 0 && f < ie_classes[c].fieldCount) "
           "ie_classes[c].fields[f].get(comp, out); }\n";
    out << "static void ie_SetFieldValue(int c, IE::Component* comp, int f, const double* in) { "
           "if (c >= 0 && c < ie_classCount && f >= 0 && f < ie_classes[c].fieldCount) "
           "ie_classes[c].fields[f].set(comp, in); }\n";
    out << "static const char* ie_GetFieldString(int c, IE::Component* comp, int f) { "
           "if (c >= 0 && c < ie_classCount && f >= 0 && f < ie_classes[c].fieldCount && "
           "ie_classes[c].fields[f].getString) return ie_classes[c].fields[f].getString(comp); "
           "return nullptr; }\n";
    out << "static void ie_SetFieldString(int c, IE::Component* comp, int f, const char* v) { "
           "if (c >= 0 && c < ie_classCount && f >= 0 && f < ie_classes[c].fieldCount && "
           "ie_classes[c].fields[f].setString) ie_classes[c].fields[f].setString(comp, v); }\n";
    out << "static IE::Component* ie_Create(int c) { "
           "return c >= 0 && c < ie_classCount ? ie_classes[c].create() : nullptr; }\n";
    out << "static void ie_Destroy(int c, IE::Component* comp) { "
           "if (comp) delete static_cast<IE::Component*>(comp); (void)c; }\n";
    out << "static void ie_AttachTransform(IE::Component* comp, IE::Transform* transform) { "
           "if (comp) comp->transform_ = transform; }\n";
    out << "static void ie_InitComponentLookup(IE::Detail::FindComponentFn findComponent, "
           "IE::Detail::FindComponentsFn findComponents) { "
           "IE::Detail::g_findComponent = findComponent; "
           "IE::Detail::g_findComponents = findComponents; }\n";
    out << "static void ie_InitDebug(IE::Detail::DebugLogFn log) { "
           "IE::Detail::g_debugLog = log; }\n";
    out << "static void ie_InitMouse(IE::Detail::GetMousePositionFn getPosition, "
           "IE::Detail::SetMousePositionFn setPosition) { "
           "IE::Detail::g_getMousePosition = getPosition; "
           "IE::Detail::g_setMousePosition = setPosition; }\n";
    out << "static void ie_InitMouseButtons(IE::Detail::MouseButtonFn getButton, "
           "IE::Detail::MouseButtonFn getButtonDown, "
           "IE::Detail::MouseButtonFn getButtonUp) { "
           "IE::Detail::g_getMouseButton = getButton; "
           "IE::Detail::g_getMouseButtonDown = getButtonDown; "
           "IE::Detail::g_getMouseButtonUp = getButtonUp; }\n";
    out << "static void ie_InitGameObject(const IE::Detail::GameObjectApi* objectApi) { "
           "IE::Detail::g_gameObjectApi = objectApi; }\n";
    out << "static const char* ie_GetClassSourcePath(int index) { "
           "return index >= 0 && index < ie_classCount ? ie_classes[index].source : nullptr; }\n";
    out << "static void ie_CallStart(IE::Component* comp) { if (comp) comp->Start(); }\n";
    out << "static void ie_CallUpdate(IE::Component* comp) { if (comp) comp->Update(); }\n";
    out << "static void ie_CallFixedUpdate(IE::Component* comp) { if (comp) comp->FixedUpdate(); }\n";
    out << "static void ie_CallDestroy(IE::Component* comp) { if (comp) comp->Destroy(); }\n\n";
    out << "static void ie_CallPhysicsEvent(IE::Component* comp, int event, IE::Collider* other) {\n"
           "    if (!comp) return;\n"
           "    switch (event) {\n"
           "    case 0: comp->OnCollisionEnter(other); break;\n"
           "    case 1: comp->OnCollisionStay(other); break;\n"
           "    case 2: comp->OnCollisionExit(other); break;\n"
           "    case 3: comp->OnTriggerEnter(other); break;\n"
           "    case 4: comp->OnTriggerStay(other); break;\n"
           "    case 5: comp->OnTriggerExit(other); break;\n"
           "    default: break;\n"
           "    }\n"
           "}\n";
    out << "static void ie_InitFixedInterval(IE::Detail::SetFixedIntervalFn setter) { "
           "IE::Detail::g_setFixedInterval = setter; }\n";
    out << "static void ie_InitAudio(const IE::Detail::AudioApi* audioApi) { "
           "IE::Detail::g_audioApi = audioApi; }\n";
    out << "static void ie_InitWindow(const IE::Detail::WindowApi* windowApi) { "
           "IE::Detail::g_windowApi = windowApi; }\n";
    out << "static void ie_InitScene(const IE::Detail::SceneApi* sceneApi) { "
           "IE::Detail::g_sceneApi = sceneApi; }\n";
    out << "static void ie_InitNetwork(const IE::Detail::NetworkApi* networkApi) { "
           "IE::Detail::g_networkApi = networkApi; }\n";
    out << "static int ie_GetComponentObjectId(IE::Component* component) { "
           "return component && IE::Detail::g_networkApi && "
           "IE::Detail::g_networkApi->GetComponentObjectId ? "
           "IE::Detail::g_networkApi->GetComponentObjectId(component) : -1; }\n";
    out << "static int ie_GetClassFlags(int c) { "
           "return c >= 0 && c < ie_classCount ? ie_classes[c].flags : 0; }\n";
    out << "static int ie_GetNetworkVariableCount(int c) { "
           "return c >= 0 && c < ie_classCount ? ie_classes[c].netVarCount : 0; }\n";
    out << "static const char* ie_GetNetworkVariableName(int c, int v) { "
           "return c >= 0 && c < ie_classCount && v >= 0 && v < ie_classes[c].netVarCount "
           "? ie_classes[c].netVars[v].name : nullptr; }\n";
    out << "static int ie_GetNetworkVariableType(int c, int v) { "
           "return c >= 0 && c < ie_classCount && v >= 0 && v < ie_classes[c].netVarCount "
           "? ie_classes[c].netVars[v].type : 0; }\n";
    out << "static const char* ie_GetNetworkVariableBlob(int c, IE::Component* comp, int v, "
           "int* outSize) { "
           "if (c >= 0 && c < ie_classCount && comp && v >= 0 && v < ie_classes[c].netVarCount) "
           "return ie_classes[c].netVars[v].get(comp, outSize); "
           "if (outSize) *outSize = 0; return nullptr; }\n";
    out << "static void ie_SetNetworkVariableBlob(int c, IE::Component* comp, int v, "
           "const char* data, int size) { "
           "if (c >= 0 && c < ie_classCount && comp && v >= 0 && v < ie_classes[c].netVarCount) "
           "ie_classes[c].netVars[v].set(comp, data, size); }\n";
    out << "static int ie_GetRpcCount(int c) { "
           "return c >= 0 && c < ie_classCount ? ie_classes[c].rpcCount : 0; }\n";
    out << "static const char* ie_GetRpcName(int c, int r) { "
           "return c >= 0 && c < ie_classCount && r >= 0 && r < ie_classes[c].rpcCount "
           "? ie_classes[c].rpcs[r].name : nullptr; }\n";
    out << "static int ie_GetRpcKind(int c, int r) { "
           "return c >= 0 && c < ie_classCount && r >= 0 && r < ie_classes[c].rpcCount "
           "? ie_classes[c].rpcs[r].kind : 0; }\n";
    out << "static void ie_CallRpc(int c, IE::Component* comp, const char* method, "
           "const char* data, int size) {\n"
           "    switch (c) {\n";
    for (size_t c = 0; c < classes.size(); ++c) {
        out << "    case " << c << ": ie_callrpc_" << c << "(comp, method, data, size); break;\n";
    }
    out << "    default: break;\n    }\n}\n";
    out << "static void ie_CallNetworkEvent(int c, IE::Component* comp, int event, int a, int b, "
           "const char* text) {\n"
           "    switch (c) {\n";
    for (size_t c = 0; c < classes.size(); ++c) {
        if (classes[c].isNetworkBehaviour) {
            out << "    case " << c << ": ie_netevent_" << c
                << "(comp, event, a, b, text); break;\n";
        }
    }
    out << "    default: break;\n    }\n}\n";
    out << "static int ie_GetNetworkBehaviourFlags(int c, IE::Component* comp) {\n"
           "    if (!comp) return 0;\n"
           "    switch (c) {\n";
    for (size_t c = 0; c < classes.size(); ++c) {
        if (!classes[c].isNetworkBehaviour) {
            continue;
        }
        out << "    case " << c << ": { auto* s = static_cast<" << classes[c].name
            << "*>(comp); return (s->syncPosition ? 1 : 0) | (s->syncRotation ? 2 : 0) | "
               "(s->syncScale ? 4 : 0) | (s->requireOwnershipForServerRpc ? 8 : 0); }\n";
    }
    out << "    default: return 0;\n    }\n}\n";
    if (webExports) {
        out << "extern \"C\" __attribute__((used)) const IE::ScriptApi* IE_GetScriptApi() {\n";
    } else {
        out << "extern \"C\" __declspec(dllexport) const IE::ScriptApi* IE_GetScriptApi() {\n";
    }
    out << "    static const IE::ScriptApi api = {\n"
           "        &ie_InitRuntime, &ie_SetDeltaTime, &ie_GetClassCount, &ie_GetClassName,\n"
           "        &ie_GetFieldCount, &ie_GetFieldName, &ie_GetFieldType, &ie_GetFieldValue,\n"
           "        &ie_SetFieldValue, &ie_Create, &ie_Destroy, &ie_AttachTransform,\n"
           "        &ie_CallStart, &ie_CallUpdate, &ie_CallDestroy, &ie_InitComponentLookup,\n"
           "        &ie_GetFieldString, &ie_SetFieldString, &ie_InitDebug, &ie_InitMouse,\n"
            "        &ie_InitMouseButtons, &ie_InitGameObject, &ie_GetClassSourcePath,\n"
            "        &ie_SetFPS, &ie_CallFixedUpdate, &ie_SetFixedInterval, &ie_SetFixedTime,\n"
           "        &ie_CallPhysicsEvent, &ie_InitFixedInterval, &ie_InitAudio,\n"
           "        &ie_InitWindow, &ie_InitScene, &ie_InitNetwork,\n"
           "        &ie_GetComponentObjectId, &ie_GetClassFlags,\n"
           "        &ie_GetNetworkVariableCount, &ie_GetNetworkVariableName,\n"
           "        &ie_GetNetworkVariableType, &ie_GetNetworkVariableBlob,\n"
           "        &ie_SetNetworkVariableBlob, &ie_GetRpcCount, &ie_GetRpcName,\n"
           "        &ie_GetRpcKind, &ie_CallRpc, &ie_CallNetworkEvent,\n"
           "        &ie_GetNetworkBehaviourFlags};\n"
           "    return &api;\n"
           "}\n";
    if (webExports) {
        out << "extern \"C\" __attribute__((used)) int IE_GetScriptApiVersion() {\n";
    } else {
        out << "extern \"C\" __declspec(dllexport) int IE_GetScriptApiVersion() {\n";
    }
    out << "    return IE::kScriptApiVersion;\n"
           "}\n";
    return out.str();
}

} // namespace

const char* ScriptFieldTypeName(ScriptFieldType type) {
    switch (type) {
    case ScriptFieldType::Float:
        return "float";
    case ScriptFieldType::Int:
        return "int";
    case ScriptFieldType::Bool:
        return "bool";
    case ScriptFieldType::Vector3:
        return "Vector3";
    case ScriptFieldType::String:
        return "string";
    case ScriptFieldType::Vector2:
        return "Vector2";
    case ScriptFieldType::Vector4:
        return "Vector4";
    case ScriptFieldType::GameObject:
        return "GameObject";
    }
    return "float";
}

ScriptParseResult ParseScriptSource(const std::string& source,
                                    const std::string& relativePath) {
    ScriptParseResult result;
    const std::vector<Tok> toks = Tokenize(source);
    for (size_t i = 0; i + 2 < toks.size(); ++i) {
        if (toks[i].kind != TokKind::Ident ||
            (toks[i].text != "class" && toks[i].text != "struct")) {
            continue;
        }
        // `struct` members are public until the first access specifier;
        // `class` members start out private, just like in C++.
        const bool defaultPublic = toks[i].text == "struct";
        if (toks[i + 1].kind != TokKind::Ident) {
            continue;
        }
        const std::string className = toks[i + 1].text;
        size_t j = i + 2;
        if (j < toks.size() && toks[j].kind == TokKind::Ident && toks[j].text == "final") {
            ++j;
        }
        if (j >= toks.size() || toks[j].text != ":") {
            continue;
        }
        ++j;
        bool derivesComponent = false;
        bool derivesNetworkBehaviour = false;
        size_t brace = toks.size();
        while (j < toks.size()) {
            const Tok& tj = toks[j];
            if (tj.kind == TokKind::Punct && tj.text == "{") {
                brace = j;
                break;
            }
            if (tj.kind == TokKind::Punct && tj.text == ";") {
                break;
            }
            if (tj.kind == TokKind::Ident && tj.text == "Component") {
                derivesComponent = true;
            }
            if (tj.kind == TokKind::Ident && tj.text == "NetworkBehaviour") {
                derivesComponent = true;
                derivesNetworkBehaviour = true;
            }
            ++j;
        }
        if (!derivesComponent || brace >= toks.size()) {
            continue;
        }
        const size_t close = MatchBrace(toks, brace);
        if (close > toks.size()) {
            result.errors.push_back(std::string(Tr("脚本 ")) + relativePath + Tr(" 中的组件类 ") + className +
                                    Tr(" 缺少结束大括号 '}'"));
            return result;
        }
        ParseComponentBody(toks, brace + 1, close - 1, defaultPublic, derivesNetworkBehaviour,
                           className, relativePath, result.classes, &result.errors);
        i = close - 1;
    }
    if (result.classes.empty()) {
        result.errors.push_back(std::string(Tr("脚本 ")) + relativePath +
                                Tr(" 中没有找到继承自 IE::Component 的组件类"));
    }
    return result;
}

std::filesystem::path ScriptBuildDir(const std::filesystem::path& projectRoot) {
    return projectRoot / L".intro_build";
}

std::filesystem::path ScriptLibraryPath(const std::filesystem::path& projectRoot) {
    return ScriptBuildDir(projectRoot) / L"IntroScripts.dll";
}

ScriptBuildResult CompileProjectScripts(const std::filesystem::path& projectRoot,
                                        const std::vector<const SceneDocument*>& scenes) {
    // Gather attached script paths in stable order, de-duplicated. The actual
    // compile only needs this snapshot, so the editor can run it on a worker
    // thread without touching scene documents off the UI thread.
    std::vector<std::string> scriptPaths;
    for (const SceneDocument* scene : scenes) {
        if (!scene) {
            continue;
        }
        for (const SceneObject& object : scene->Objects()) {
            for (const SceneScriptInstance& script : object.scripts) {
                if (script.path.empty() || script.path.rfind("@plugin/", 0) == 0) {
                    continue;
                }
                if (std::find(scriptPaths.begin(), scriptPaths.end(), script.path) ==
                    scriptPaths.end()) {
                    scriptPaths.push_back(script.path);
                }
            }
        }
    }
    return CompileProjectScriptPaths(projectRoot, scriptPaths);
}

ScriptGlueResult GenerateWebScriptGlue(
    const std::filesystem::path& projectRoot,
    const std::vector<std::string>& requestedScriptPaths) {
    ScriptGlueResult result;
    std::error_code ec;
    const std::filesystem::path root =
        std::filesystem::absolute(projectRoot, ec).lexically_normal();
    std::vector<std::string> scriptPaths;
    for (const std::string& path : requestedScriptPaths) {
        if (!path.empty() &&
            std::find(scriptPaths.begin(), scriptPaths.end(), path) == scriptPaths.end()) {
            scriptPaths.push_back(path);
        }
    }
    std::vector<std::string> absoluteScripts;
    for (const std::string& rel : scriptPaths) {
        const std::filesystem::path abs =
            (root / std::filesystem::path(Utf8ToWide(rel))).lexically_normal();
        if (!std::filesystem::is_regular_file(abs, ec)) {
            result.messages.push_back(std::string(Tr("找不到脚本文件：")) + rel);
            continue;
        }
        std::ifstream input(abs, std::ios::binary);
        std::ostringstream buffer;
        buffer << input.rdbuf();
        const ScriptParseResult parsed = ParseScriptSource(buffer.str(), rel);
        for (const std::string& error : parsed.errors) {
            result.messages.push_back(error);
        }
        for (const ScriptClassInfo& cls : parsed.classes) {
            result.classes.push_back(cls);
        }
        absoluteScripts.push_back(PathWithForwardSlashes(abs));
    }
    if (!result.messages.empty()) {
        result.success = false;
        result.summary = "脚本解析失败";
        return result;
    }
    result.glue = GenerateGlueSource(result.classes, absoluteScripts, true);
    result.success = true;
    result.summary = std::string(Tr("已生成 Web 脚本胶水（")) + std::to_string(result.classes.size()) +
                     Tr(" 个组件类）");
    return result;
}

ScriptBuildResult CompileProjectScriptPaths(
    const std::filesystem::path& projectRoot,
    const std::vector<std::string>& requestedScriptPaths) {
    // The compiler writes shared files (generated_components.cpp, the DLL and
    // its object files) under .intro_build. Serialize builds so an editor
    // worker compile and a background packaging compile can never interleave.
    static std::mutex compileMutex;
    std::lock_guard<std::mutex> compileLock(compileMutex);

    ScriptBuildResult result;
    // Paths handed to cmd.exe/cl must be absolute: the compiler runs with the
    // project root as its working directory, so a relative glue path would be
    // resolved a second time below that directory.
    const std::filesystem::path root = std::filesystem::absolute(projectRoot).lexically_normal();
    const std::filesystem::path buildDir = ScriptBuildDir(root);
    std::error_code ec;
    std::filesystem::create_directories(buildDir, ec);

    // #line directives (and therefore compiler diagnostics) use forward
    // slashes; normalize against the same spelling so paths are shortened.
    const std::string projectRootUtf8 = PathWithForwardSlashes(root);

    // Stable, de-duplicated snapshot of the script paths to compile.
    std::vector<std::string> scriptPaths;
    for (const std::string& path : requestedScriptPaths) {
        if (!path.empty() &&
            std::find(scriptPaths.begin(), scriptPaths.end(), path) == scriptPaths.end()) {
            scriptPaths.push_back(path);
        }
    }

    std::vector<std::string> absoluteScripts;
    std::vector<ScriptClassInfo> classes;
    bool parseFailed = false;
    for (const std::string& rel : scriptPaths) {
        const std::filesystem::path abs =
            (root / std::filesystem::path(Utf8ToWide(rel))).lexically_normal();
        if (!std::filesystem::is_regular_file(abs, ec)) {
            result.messages.push_back(
                {ScriptMessage::Kind::Error, std::string(Tr("找不到脚本文件：")) + rel});
            parseFailed = true;
            continue;
        }
        std::ifstream in(abs, std::ios::binary);
        std::ostringstream buffer;
        buffer << in.rdbuf();
        const ScriptParseResult parsed = ParseScriptSource(buffer.str(), rel);
        if (!parsed.errors.empty()) {
            for (const std::string& error : parsed.errors) {
                result.messages.push_back({ScriptMessage::Kind::Error, error});
            }
            parseFailed = true;
        }
        for (const ScriptClassInfo& cls : parsed.classes) {
            classes.push_back(cls);
        }
        absoluteScripts.push_back(PathWithForwardSlashes(abs));
    }
    if (parseFailed) {
        result.success = false;
        result.summary = "脚本解析失败";
        return result;
    }

    const std::filesystem::path gluePath = buildDir / L"generated_components.cpp";
    const std::string glue = GenerateGlueSource(classes, absoluteScripts);
    const std::filesystem::path dllPath = ScriptLibraryPath(root);
    result.classes = classes;
    const std::filesystem::path cachePath = buildDir / L"script_cache.txt";
    const std::string fingerprint =
        ScriptBuildFingerprint(root, buildDir, glue);
    const std::string cachedFingerprint = TrimText(ReadSmallTextFile(cachePath));
    const uintmax_t dllSize = std::filesystem::is_regular_file(dllPath, ec)
                                  ? std::filesystem::file_size(dllPath, ec)
                                  : 0;
    if (!ec && dllSize > 0 && cachedFingerprint == fingerprint) {
        result.success = true;
        result.didCompile = false;
        result.summary = std::string(Tr("脚本未变化，已跳过编译（共 ")) +
                         std::to_string(classes.size()) + Tr(" 个组件类）");
        return result;
    }
    // Never let an old "last build succeeded" stamp survive the start of a
    // new compile. If compilation fails (or the editor closes midway), the
    // next click must compile instead of trusting a possibly stale DLL.
    std::filesystem::remove(cachePath, ec);
    {
        std::ofstream out(gluePath, std::ios::binary | std::ios::trunc);
        out.write(glue.data(), static_cast<std::streamsize>(glue.size()));
    }
    result.didCompile = true;

    // Locate Visual Studio through vswhere (never opens a window).
    std::filesystem::path vswhere;
    wchar_t pf86[MAX_PATH] = {};
    if (GetEnvironmentVariableW(L"ProgramFiles(x86)", pf86, MAX_PATH) > 0) {
        vswhere = std::filesystem::path(pf86) / L"Microsoft Visual Studio" / L"Installer" /
                  L"vswhere.exe";
    }
    if (vswhere.empty() || !std::filesystem::is_regular_file(vswhere, ec)) {
        vswhere = L"C:/Program Files (x86)/Microsoft Visual Studio/Installer/vswhere.exe";
    }
    if (!std::filesystem::is_regular_file(vswhere, ec)) {
        result.messages.push_back(
            {ScriptMessage::Kind::Error, "找不到 vswhere.exe，无法定位 Visual Studio C++ 编译器"});
        result.summary = "脚本编译失败";
        return result;
    }

    std::wstring installPath;
    {
        std::wstring cmd = QuoteArg(vswhere.wstring()) +
                           L" -latest -products * -requires "
                           L"Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property "
                           L"installationPath";
        std::string output;
        DWORD exitCode = 0;
        if (!RunProcessCapture(L"", cmd, root, &output, &exitCode) || exitCode != 0) {
            result.messages.push_back(
                {ScriptMessage::Kind::Error, "无法运行 vswhere.exe 定位 Visual Studio"});
            result.summary = "脚本编译失败";
            return result;
        }
        std::string trimmed = TrimText(output);
        // Take the first non-empty line (vswhere may print several installs).
        const size_t nl = trimmed.find('\n');
        if (nl != std::string::npos) {
            trimmed = TrimText(trimmed.substr(0, nl));
        }
        installPath = Utf8ToWide(trimmed);
    }
    const std::filesystem::path vcvars =
        std::filesystem::path(installPath) / L"VC" / L"Auxiliary" / L"Build" /
        L"vcvars64.bat";
    if (installPath.empty() || !std::filesystem::is_regular_file(vcvars, ec)) {
        result.messages.push_back(
            {ScriptMessage::Kind::Error,
             "找不到 Visual Studio C++ 生成工具（vcvars64.bat）"});
        result.summary = "脚本编译失败";
        return result;
    }

    const std::filesystem::path runtimeDir =
        RuntimeHeaderPath().parent_path();
    std::wostringstream command;
    // /MT: the script DLL is bundled into packaged executables and must not
    // depend on the Visual C++ redistributable being installed on the player
    // machine. /MT links the static CRT into IntroScripts.dll.
    command << L"cmd.exe /d /s /c \"\"" << vcvars.wstring()
            << L"\" >nul && cl /nologo /std:c++17 /EHsc /utf-8 /W4 /LD /O2 /MT "
            << L"/I\"" << runtimeDir.generic_wstring() << L"\" ";
    // User sources are embedded in the glue (so an example class without a
    // trailing semicolon can be normalized without editing the user's file).
    // Add each source directory as an include path for local helper headers.
    for (const std::string& script : absoluteScripts) {
        command << L"/I\""
                << std::filesystem::path(Utf8ToWide(script)).parent_path().generic_wstring()
                << L"\" ";
    }
    command
            << QuoteArg(gluePath.generic_wstring()) << L" /Fe:"
            << QuoteArg(dllPath.generic_wstring()) << L" /Fo:"
            << QuoteArg(buildDir.generic_wstring() + L"/") << L"\"";
    std::string rawOutput;
    DWORD exitCode = 1;
    const bool ran =
        RunProcessCapture(L"", command.str(), root, &rawOutput, &exitCode);
    if (!ran) {
        result.messages.push_back(
            {ScriptMessage::Kind::Error, "无法启动 C++ 编译器进程"});
        result.summary = "脚本编译失败";
        return result;
    }

    // Parse compiler diagnostics.
    std::istringstream lines(rawOutput);
    std::string line;
    int errorCount = 0;
    int warningCount = 0;
    while (std::getline(lines, line)) {
        const std::string trimmed = TrimText(line);
        if (trimmed.empty()) {
            continue;
        }
        const std::string lower = LowerAscii(trimmed);
        if (lower.find("microsoft (r)") != std::string::npos ||
            lower.find("copyright (c)") != std::string::npos ||
            lower.find("vcvars64.bat") != std::string::npos) {
            continue;
        }
        const bool isError = lower.find("error c") != std::string::npos ||
                             lower.find("error lnk") != std::string::npos ||
                             lower.find("fatal error") != std::string::npos ||
                             lower.find("error d") != std::string::npos;
        const bool isWarning = lower.find("warning c") != std::string::npos ||
                               lower.find("warning lnk") != std::string::npos;
        if (isError) {
            ++errorCount;
            result.messages.push_back(
                {ScriptMessage::Kind::Error, NormalizeDiagnostic(trimmed, projectRootUtf8)});
        } else if (isWarning) {
            ++warningCount;
            result.messages.push_back(
                {ScriptMessage::Kind::Warning, NormalizeDiagnostic(trimmed, projectRootUtf8)});
        }
    }
    result.success = exitCode == 0 && errorCount == 0;
    if (result.success) {
        {
            std::ofstream stamp(cachePath, std::ios::binary | std::ios::trunc);
            stamp << fingerprint << '\n';
        }
        result.summary = std::string(Tr("编译成功：")) + std::to_string(classes.size()) + Tr(" 个组件类");
        if (warningCount > 0) {
            result.summary += std::string(Tr("，")) + std::to_string(warningCount) + Tr(" 条警告");
        }
        return result;
    }
    if (errorCount == 0) {
        result.messages.push_back({ScriptMessage::Kind::Error,
                                   std::string(Tr("编译器退出码 ")) + std::to_string(exitCode) +
                                       Tr("，未解析到具体诊断信息")});
    }
    result.summary = std::string(Tr("编译失败：")) + std::to_string(std::max(1, errorCount)) + Tr(" 个错误");
    return result;
}

ScriptBuildResult CompileProjectScripts(const std::filesystem::path& projectRoot,
                                        const SceneDocument& scene) {
    return CompileProjectScripts(projectRoot,
                                 std::vector<const SceneDocument*>{&scene});
}

// ---------------------------------------------------------------------------
// ScriptLibrary
// ---------------------------------------------------------------------------

ScriptLibrary::~ScriptLibrary() {
    Unload();
}

bool ScriptLibrary::Load(const std::filesystem::path& dllPath, std::string* error) {
    Unload();
    HMODULE module = LoadLibraryW(dllPath.c_str());
    if (!module) {
        if (error) {
            *error = std::string(Tr("无法加载脚本库：")) + Utf8FromWide(dllPath.wstring());
        }
        return false;
    }
    using GetApiFn = const IE::ScriptApi* (*)();
    GetApiFn getApi = reinterpret_cast<GetApiFn>(
        reinterpret_cast<void*>(GetProcAddress(module, "IE_GetScriptApi")));
    if (!getApi) {
        FreeLibrary(module);
        if (error) {
            *error = "脚本库缺少 IE_GetScriptApi 导出";
        }
        return false;
    }
    using GetApiVersionFn = int (*)();
    GetApiVersionFn getVersion = reinterpret_cast<GetApiVersionFn>(
        reinterpret_cast<void*>(GetProcAddress(module, "IE_GetScriptApiVersion")));
    if (!getVersion || getVersion() != IE::kScriptApiVersion) {
        FreeLibrary(module);
        if (error) {
            *error = "脚本库版本过旧，请在编辑器中重新编译脚本后再运行";
        }
        return false;
    }
    const IE::ScriptApi* api = getApi();
    if (!api || !api->GetClassCount || !api->Create || !api->CallUpdate) {
        FreeLibrary(module);
        if (error) {
            *error = "脚本库接口不完整";
        }
        return false;
    }
    module_ = module;
    api_ = api;
    classNames_.clear();
    const int count = api->GetClassCount();
    for (int i = 0; i < count; ++i) {
        const char* name = api->GetClassName ? api->GetClassName(i) : nullptr;
        classNames_.push_back(name ? name : "");
    }
    return true;
}

void ScriptLibrary::Unload() {
    if (module_) {
        FreeLibrary(static_cast<HMODULE>(module_));
    }
    module_ = nullptr;
    api_ = nullptr;
    classNames_.clear();
}

int ScriptLibrary::FindClass(const std::string& className) const {
    for (size_t i = 0; i < classNames_.size(); ++i) {
        if (classNames_[i] == className) {
            return static_cast<int>(i);
        }
    }
    return -1;
}

} // namespace intro
