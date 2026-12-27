// Document tokenization and indexing of user types, members, variables, and receivers.
struct DocToken {
    std::string text;
    std::size_t begin = 0;
    std::size_t end = 0;
    bool ident = false;
};

struct UserMember {
    std::string name;
    std::string type;
    std::string signature;
    CompletionKind kind = CompletionKind::Field;
    bool isPublic = true;
    bool isStatic = false;
};

struct UserType {
    std::string name;
    std::vector<std::string> bases;
    std::vector<UserMember> members;
    std::size_t bodyBegin = 0;
    std::size_t bodyEnd = 0;
};

struct UserVariable {
    std::string name;
    std::string type;
    std::size_t scopeBegin = 0;
    std::size_t scopeEnd = 0;
    std::size_t declaredAt = 0;
};

struct DocumentIndex {
    std::string clean;
    std::vector<DocToken> tokens;
    std::vector<int> matching;
    std::vector<std::pair<std::size_t, std::size_t>> braces;
    std::vector<UserType> types;
    std::vector<UserVariable> variables;
};

bool IsIdentifierToken(const DocToken& token) {
    return token.ident;
}

bool IsTypeSpecifierKeyword(const std::string& word) {
    static const std::unordered_set<std::string> kTypes = {
        "auto",    "bool",     "char",     "char8_t", "char16_t",
        "char32_t", "double",  "float",    "int",     "long",
        "short",   "signed",   "unsigned", "void",    "wchar_t",
        "size_t",  "ptrdiff_t", "int8_t",  "uint8_t", "int16_t",
        "uint16_t", "int32_t", "uint32_t", "int64_t", "uint64_t",
    };
    return kTypes.count(word) != 0;
}

bool IsDeclarationQualifier(const std::string& word) {
    return word == "const" || word == "volatile" || word == "static" ||
           word == "mutable" || word == "constexpr" || word == "constinit" ||
           word == "inline" || word == "extern" || word == "register" ||
           word == "virtual" || word == "explicit" || word == "friend" ||
           word == "thread_local" || word == "typename" || word == "struct" ||
           word == "class" || word == "enum" || word == "union";
}

bool IsControlWord(const std::string& word) {
    static const std::unordered_set<std::string> kWords = {
        "if", "else", "for", "while", "switch", "catch", "return", "sizeof",
        "alignof", "decltype", "noexcept", "throw", "new", "delete", "case",
        "do", "try", "using", "namespace", "typedef", "static_assert", "public",
        "private", "protected", "this", "operator", "template", "requires",
    };
    return kWords.count(word) != 0;
}

// Replaces comments, string/character literals and preprocessor directives
// with spaces while keeping every original byte offset intact.
std::string CompletionCleanSource(const std::string& source) {
    std::string clean = source;
    const std::size_t n = clean.size();
    std::size_t i = 0;
    bool atLineStart = true;
    while (i < n) {
        const char c = clean[i];
        if (c == '\n') {
            atLineStart = true;
            ++i;
            continue;
        }
        if (atLineStart && (c == ' ' || c == '\t' || c == '\r')) {
            ++i;
            continue;
        }
        if (atLineStart && c == '#') {
            while (i < n && clean[i] != '\n') {
                clean[i++] = ' ';
            }
            continue;
        }
        atLineStart = false;
        if (c == '/' && i + 1 < n && clean[i + 1] == '/') {
            while (i < n && clean[i] != '\n') {
                clean[i++] = ' ';
            }
            continue;
        }
        if (c == '/' && i + 1 < n && clean[i + 1] == '*') {
            clean[i++] = ' ';
            clean[i++] = ' ';
            while (i < n) {
                if (clean[i] == '*' && i + 1 < n && clean[i + 1] == '/') {
                    clean[i++] = ' ';
                    clean[i++] = ' ';
                    break;
                }
                if (clean[i] != '\n') {
                    clean[i] = ' ';
                }
                ++i;
            }
            continue;
        }
        // Raw string literal: R"delimiter( ... )delimiter".
        if (c == 'R' && i + 1 < n && clean[i + 1] == '"') {
            const std::size_t open = clean.find('(', i + 2);
            if (open != std::string::npos) {
                const std::string delimiter = clean.substr(i + 2, open - i - 2);
                const std::string terminator = ")" + delimiter + "\"";
                const std::size_t close = clean.find(terminator, open + 1);
                const std::size_t end =
                    close == std::string::npos ? n : close + terminator.size();
                for (std::size_t k = i; k < end; ++k) {
                    if (clean[k] != '\n') {
                        clean[k] = ' ';
                    }
                }
                i = end;
                continue;
            }
        }
        if (c == '"' || c == '\'') {
            const char quote = c;
            clean[i++] = ' ';
            while (i < n) {
                if (clean[i] == '\\' && i + 1 < n) {
                    if (clean[i] != '\n') {
                        clean[i] = ' ';
                    }
                    if (clean[i + 1] != '\n') {
                        clean[i + 1] = ' ';
                    }
                    i += 2;
                    continue;
                }
                const char current = clean[i];
                if (current != '\n') {
                    clean[i] = ' ';
                }
                ++i;
                if (current == quote) {
                    break;
                }
            }
            continue;
        }
        ++i;
    }
    return clean;
}

std::vector<DocToken> CompletionTokenize(const std::string& clean) {
    std::vector<DocToken> tokens;
    std::size_t i = 0;
    while (i < clean.size()) {
        const unsigned char c = static_cast<unsigned char>(clean[i]);
        if (std::isspace(c)) {
            ++i;
            continue;
        }
        const std::size_t begin = i;
        if (IsCompletionWordStart(clean[i])) {
            ++i;
            while (i < clean.size() && IsCompletionWordChar(clean[i])) {
                ++i;
            }
            tokens.push_back(
                {clean.substr(begin, i - begin), begin, i, true});
        } else if (c >= '0' && c <= '9') {
            ++i;
            while (i < clean.size() &&
                   (IsCompletionWordChar(clean[i]) || clean[i] == '.')) {
                ++i;
            }
            tokens.push_back({clean.substr(begin, i - begin), begin, i, false});
        } else if ((clean[i] == ':' || clean[i] == '-') && i + 1 < clean.size() &&
                   ((clean[i] == ':' && clean[i + 1] == ':') ||
                    (clean[i] == '-' && clean[i + 1] == '>'))) {
            i += 2;
            tokens.push_back({clean.substr(begin, 2), begin, i, false});
        } else {
            ++i;
            tokens.push_back({clean.substr(begin, 1), begin, i, false});
        }
    }
    return tokens;
}

std::string JoinTypeTokens(const std::vector<DocToken>& tokens, std::size_t begin,
                           std::size_t end) {
    std::string out;
    for (std::size_t i = begin; i < end && i < tokens.size(); ++i) {
        const std::string& text = tokens[i].text;
        const bool spaceBefore =
            !out.empty() && text != "::" && text != "<" && text != ">" &&
            text != "," && text != "*" && text != "&" && text != "[" && text != "]" &&
            text != "..." && text != "(" && text != ")";
        const char last = out.empty() ? '\0' : out.back();
        const bool previousJoins =
            last == ':' || last == '<' || last == '*' || last == '&' || last == '(';
        if (spaceBefore && !previousJoins) {
            out.push_back(' ');
        }
        out += text;
    }
    return out;
}

std::string CollapseSignature(const std::string& source, std::size_t begin,
                              std::size_t end) {
    std::string out;
    bool pendingSpace = false;
    for (std::size_t i = begin; i < end && i < source.size(); ++i) {
        const unsigned char c = static_cast<unsigned char>(source[i]);
        if (std::isspace(c)) {
            pendingSpace = !out.empty();
            continue;
        }
        if (pendingSpace) {
            out.push_back(' ');
            pendingSpace = false;
        }
        out.push_back(source[i]);
    }
    return out;
}

bool ParseTypeSpecifier(const std::vector<DocToken>& tokens, std::size_t& at,
                        std::size_t limit, std::string& typeText,
                        std::string& baseName) {
    while (at < limit && tokens[at].text == "[") {
        int depth = 0;
        while (at < limit) {
            if (tokens[at].text == "[") {
                ++depth;
            } else if (tokens[at].text == "]") {
                --depth;
                if (depth == 0) {
                    ++at;
                    break;
                }
            }
            ++at;
        }
    }
    while (at < limit && IsDeclarationQualifier(tokens[at].text)) {
        ++at;
    }
    if (at >= limit) {
        return false;
    }
    const std::size_t start = at;
    if (tokens[at].ident && IsTypeSpecifierKeyword(tokens[at].text)) {
        while (at < limit && tokens[at].ident &&
               IsTypeSpecifierKeyword(tokens[at].text)) {
            ++at;
        }
    } else if (tokens[at].ident && !IsControlWord(tokens[at].text) &&
               !IsDeclarationQualifier(tokens[at].text)) {
        ++at;
        while (at + 1 < limit && tokens[at].text == "::" && tokens[at + 1].ident) {
            at += 2;
        }
        if (at < limit && tokens[at].text == "<") {
            int depth = 0;
            while (at < limit) {
                if (tokens[at].text == "<") {
                    ++depth;
                } else if (tokens[at].text == ">") {
                    --depth;
                    if (depth == 0) {
                        ++at;
                        break;
                    }
                } else if (tokens[at].text == ";" || tokens[at].text == "{") {
                    return false;
                }
                ++at;
            }
            if (depth != 0) {
                return false;
            }
        }
    } else {
        return false;
    }
    while (at < limit &&
           (tokens[at].text == "const" || tokens[at].text == "volatile")) {
        ++at;
    }
    typeText = JoinTypeTokens(tokens, start, at);
    baseName = LastTypeSegment(typeText);
    return !baseName.empty();
}

std::size_t InnermostBraceScope(const DocumentIndex& index, std::size_t tokenIndex,
                                std::size_t* scopeEnd) {
    std::size_t bestOpen = 0;
    std::size_t bestClose = index.tokens.empty() ? 0 : index.tokens.size() - 1;
    bool found = false;
    for (const auto& brace : index.braces) {
        if (brace.first < tokenIndex && tokenIndex < brace.second &&
            (!found || brace.first > bestOpen)) {
            bestOpen = brace.first;
            bestClose = brace.second;
            found = true;
        }
    }
    if (!found) {
        *scopeEnd = index.clean.size();
        return 0;
    }
    *scopeEnd = index.tokens[bestClose].end;
    return index.tokens[bestOpen].begin;
}

void AddIndexedVariable(DocumentIndex& index, std::size_t tokenIndex,
                        const std::string& name, const std::string& type) {
    if (name.empty() || type.empty()) {
        return;
    }
    UserVariable variable;
    variable.name = name;
    variable.type = type;
    std::size_t scopeEnd = index.clean.size();
    const std::size_t scopeBegin = InnermostBraceScope(index, tokenIndex, &scopeEnd);
    variable.scopeBegin = scopeBegin;
    variable.scopeEnd = scopeEnd;
    variable.declaredAt = index.tokens[tokenIndex].begin;
    index.variables.push_back(std::move(variable));
}

void TryParseVariablesAt(DocumentIndex& index, std::size_t start, std::size_t limit) {
    const std::vector<DocToken>& tokens = index.tokens;
    if (start >= limit || !tokens[start].ident) {
        return;
    }
    if (start > 0) {
        const std::string& previous = tokens[start - 1].text;
        if (previous != ";" && previous != "{" && previous != "}" &&
            previous != "(" && previous != "," && previous != ":" &&
            previous != "public" && previous != "private" &&
            previous != "protected") {
            return;
        }
    }
    std::size_t at = start;
    std::string baseType;
    std::string baseName;
    if (!ParseTypeSpecifier(tokens, at, limit, baseType, baseName)) {
        return;
    }
    // Direct initialization with parentheses is usually a function
    // declaration at this level; leave it to member parsing instead.
    auto parseDeclarator = [&](std::size_t& cursor, const std::string& typePrefix,
                               bool first) -> bool {
        const std::size_t pointerStart = cursor;
        while (cursor < limit &&
               (tokens[cursor].text == "*" || tokens[cursor].text == "&" ||
                tokens[cursor].text == "const" || tokens[cursor].text == "volatile")) {
            ++cursor;
        }
        if (cursor >= limit || !tokens[cursor].ident ||
            IsControlWord(tokens[cursor].text) ||
            IsTypeSpecifierKeyword(tokens[cursor].text)) {
            return false;
        }
        const std::size_t nameIndex = cursor;
        const std::string name = tokens[cursor].text;
        ++cursor;
        if (cursor >= limit) {
            return false;
        }
        const std::string& after = tokens[cursor].text;
        if (after != "=" && after != ";" && after != "," && after != "{" &&
            after != "[" && after != ")" && after != ":") {
            return false;
        }
        std::string type = typePrefix;
        if (!first) {
            const std::string pointerText =
                JoinTypeTokens(tokens, pointerStart, nameIndex);
            if (pointerText.rfind("*", 0) != std::string::npos ||
                pointerText.rfind("&", 0) != std::string::npos) {
                std::string suffix;
                for (std::size_t k = pointerStart; k < nameIndex; ++k) {
                    if (tokens[k].text == "*" || tokens[k].text == "&") {
                        suffix += tokens[k].text;
                    }
                }
                type += suffix;
            }
        } else {
            type = JoinTypeTokens(tokens, start, nameIndex);
        }
        AddIndexedVariable(index, nameIndex, name, type);
        // Skip an optional array suffix and initializer.
        while (cursor < limit) {
            if (tokens[cursor].text == "[") {
                int depth = 0;
                while (cursor < limit) {
                    if (tokens[cursor].text == "[") {
                        ++depth;
                    } else if (tokens[cursor].text == "]") {
                        --depth;
                        if (depth == 0) {
                            ++cursor;
                            break;
                        }
                    }
                    ++cursor;
                }
                continue;
            }
            if (tokens[cursor].text == "=" || tokens[cursor].text == "{" ||
                tokens[cursor].text == "(") {
                const std::string open = tokens[cursor].text;
                const std::string close =
                    open == "=" ? "" : (open == "{" ? "}" : ")");
                if (open == "=") {
                    ++cursor;
                    int paren = 0;
                    int bracket = 0;
                    int brace = 0;
                    int angle = 0;
                    while (cursor < limit) {
                        const std::string& text = tokens[cursor].text;
                        if (text == "(") ++paren;
                        else if (text == ")") { if (paren == 0) break; --paren; }
                        else if (text == "[") ++bracket;
                        else if (text == "]") --bracket;
                        else if (text == "{") ++brace;
                        else if (text == "}") { if (brace == 0) break; --brace; }
                        else if (text == "<") ++angle;
                        else if (text == ">") { if (angle > 0) --angle; }
                        if (paren == 0 && bracket == 0 && brace == 0 && angle == 0 &&
                            (text == "," || text == ";" || text == ")")) {
                            break;
                        }
                        ++cursor;
                    }
                } else {
                    int depth = 0;
                    while (cursor < limit) {
                        if (tokens[cursor].text == open) {
                            ++depth;
                        } else if (tokens[cursor].text == close) {
                            --depth;
                            if (depth == 0) {
                                ++cursor;
                                break;
                            }
                        }
                        ++cursor;
                    }
                }
                continue;
            }
            break;
        }
        return true;
    };
    std::size_t cursor = at;
    if (cursor >= limit) {
        return;
    }
    if (tokens[cursor].text == "(") {
        return; // function declaration, not a variable
    }
    if (!parseDeclarator(cursor, baseType, true)) {
        return;
    }
    // Additional comma-separated declarators share the base type.
    while (cursor < limit && tokens[cursor].text == ",") {
        ++cursor;
        if (!parseDeclarator(cursor, baseName, false)) {
            break;
        }
    }
}

bool ParseClassDefinitionAt(DocumentIndex& index, std::size_t keywordIndex,
                            UserType& result) {
    const std::vector<DocToken>& tokens = index.tokens;
    std::size_t at = keywordIndex + 1;
    while (at < tokens.size() &&
           (tokens[at].text == "final" || tokens[at].text == "alignas" ||
            tokens[at].text == "__declspec")) {
        if ((tokens[at].text == "alignas" || tokens[at].text == "__declspec") &&
            at + 1 < tokens.size() && tokens[at + 1].text == "(") {
            const int close = index.matching[at + 1];
            if (close < 0) {
                return false;
            }
            at = static_cast<std::size_t>(close) + 1;
            continue;
        }
        ++at;
    }
    if (at >= tokens.size() || !tokens[at].ident ||
        IsControlWord(tokens[at].text)) {
        return false;
    }
    result.name = tokens[at].text;
    ++at;
    if (at < tokens.size() && tokens[at].text == "final") {
        ++at;
    }
    if (at >= tokens.size() ||
        (tokens[at].text != ":" && tokens[at].text != "{")) {
        return false;
    }
    if (at < tokens.size() && tokens[at].text == ":") {
        ++at;
        int angle = 0;
        int paren = 0;
        std::size_t baseStart = at;
        auto addBase = [&](std::size_t begin, std::size_t end) {
            std::string name;
            for (std::size_t k = begin; k < end; ++k) {
                if (tokens[k].text == "<") {
                    break;
                }
                if (tokens[k].text == "::") {
                    if (!name.empty()) {
                        name += "::";
                    }
                    continue;
                }
                if (tokens[k].ident && tokens[k].text != "public" &&
                    tokens[k].text != "private" && tokens[k].text != "protected" &&
                    tokens[k].text != "virtual") {
                    name += tokens[k].text;
                }
            }
            if (!name.empty()) {
                result.bases.push_back(name);
            }
        };
        for (; at < tokens.size(); ++at) {
            const std::string& text = tokens[at].text;
            if (text == "<") ++angle;
            else if (text == ">") { if (angle > 0) --angle; }
            else if (text == "(") ++paren;
            else if (text == ")") { if (paren > 0) --paren; }
            if (angle == 0 && paren == 0 && (text == "," || text == "{")) {
                addBase(baseStart, at);
                if (text == ",") {
                    baseStart = at + 1;
                    continue;
                }
                break;
            }
        }
    }
    while (at < tokens.size() && tokens[at].text != "{" &&
           tokens[at].text != ";") {
        ++at;
    }
    if (at >= tokens.size() || tokens[at].text != "{" || index.matching[at] < 0) {
        return false;
    }
    result.bodyBegin = at + 1;
    result.bodyEnd = static_cast<std::size_t>(index.matching[at]);
    return true;
}

// The member scanner above is split into a compact second pass so the
// declaration range is explicit and cannot be confused by a cursor update.
void ParseMemberDeclarations(DocumentIndex& index, UserType& type, bool isPublic,
                             std::size_t declBegin, std::size_t declEnd) {
    const std::vector<DocToken>& tokens = index.tokens;
    if (declBegin >= declEnd) {
        return;
    }
    // Body-less method: `return type Name(params) qualifiers;`.
    std::size_t firstParen = std::string::npos;
    std::size_t parenClose = std::string::npos;
    int angle = 0;
    for (std::size_t i = declBegin; i < declEnd; ++i) {
        const std::string& text = tokens[i].text;
        if (text == "<") ++angle;
        else if (text == ">") { if (angle > 0) --angle; }
        if (angle == 0 && (text == "=" || text == "{" || text == ";")) {
            break;
        }
        if (text == "(" && angle == 0) {
            firstParen = i;
            if (index.matching[i] >= 0 &&
                static_cast<std::size_t>(index.matching[i]) < declEnd) {
                parenClose = static_cast<std::size_t>(index.matching[i]);
            }
            break;
        }
    }
    if (firstParen != std::string::npos && firstParen > declBegin &&
        tokens[firstParen - 1].ident && tokens[firstParen - 1].text != "operator" &&
        parenClose != std::string::npos) {
        const std::size_t nameIndex = firstParen - 1;
        bool looksLikeFunction = nameIndex > declBegin;
        const std::size_t afterParen = parenClose + 1;
        if (looksLikeFunction && afterParen < declEnd) {
            const std::string& after = tokens[afterParen].text;
            looksLikeFunction = after == "const" || after == "noexcept" ||
                                after == "override" || after == "final" ||
                                after == "=" || after == "->" || after == "volatile" ||
                                after == "&" || after == "&&";
        }
        if (parenClose > firstParen + 1 &&
            (tokens[firstParen + 1].text == "{" ||
             tokens[firstParen + 1].text == "(" ) &&
            tokens[firstParen + 1].text != "(") {
            looksLikeFunction = false;
        }
        // A direct-initialized field has a literal / identifier value instead
        // of a parameter declaration. Treat an empty parameter list or a
        // typed parameter list as a method.
        if (parenClose > firstParen + 1 && looksLikeFunction) {
            std::size_t probe = firstParen + 1;
            std::string dummyType;
            std::string dummyBase;
            std::size_t beforeProbe = probe;
            if (!ParseTypeSpecifier(tokens, probe, parenClose, dummyType, dummyBase) ||
                probe == beforeProbe) {
                looksLikeFunction = false;
            }
        }
        if (looksLikeFunction) {
            UserMember member;
            member.name = tokens[nameIndex].text;
            member.kind = CompletionKind::Method;
            member.isPublic = isPublic;
            for (std::size_t k = declBegin; k < nameIndex; ++k) {
                if (tokens[k].text == "static") {
                    member.isStatic = true;
                    break;
                }
            }
            std::size_t signatureEnd = parenClose + 1;
            while (signatureEnd < declEnd &&
                   tokens[signatureEnd].text != "=" &&
                   tokens[signatureEnd].text != "->") {
                ++signatureEnd;
            }
            member.signature = CollapseSignature(index.clean, tokens[declBegin].begin,
                                                  tokens[signatureEnd - 1].end);
            type.members.push_back(std::move(member));
            return;
        }
    }
    // Fields, possibly comma-separated and with brace/paren initializers.
    std::vector<std::pair<std::size_t, std::size_t>> segments;
    std::size_t segmentStart = declBegin;
    int paren = 0, bracket = 0, brace = 0, angleDepth = 0;
    for (std::size_t i = declBegin; i < declEnd; ++i) {
        const std::string& text = tokens[i].text;
        if (text == "(") ++paren;
        else if (text == ")") { if (paren > 0) --paren; }
        else if (text == "[") ++bracket;
        else if (text == "]") { if (bracket > 0) --bracket; }
        else if (text == "{") ++brace;
        else if (text == "}") { if (brace > 0) --brace; }
        else if (text == "<") ++angleDepth;
        else if (text == ">") { if (angleDepth > 0) --angleDepth; }
        if (text == "," && paren == 0 && bracket == 0 && brace == 0 &&
            angleDepth == 0) {
            segments.emplace_back(segmentStart, i);
            segmentStart = i + 1;
        }
    }
    segments.emplace_back(segmentStart, declEnd);
    std::string baseType;
    for (std::size_t s = 0; s < segments.size(); ++s) {
        const std::size_t begin = segments[s].first;
        const std::size_t end = segments[s].second;
        if (begin >= end) {
            continue;
        }
        std::size_t declaratorBegin = begin;
        if (s == 0) {
            while (declaratorBegin < end &&
                   (IsDeclarationQualifier(tokens[declaratorBegin].text) ||
                    tokens[declaratorBegin].text == "IE_FIELD")) {
                ++declaratorBegin;
            }
            std::size_t typeEnd = declaratorBegin;
            std::string parsedType;
            std::string parsedBase;
            if (!ParseTypeSpecifier(tokens, typeEnd, end, parsedType, parsedBase)) {
                continue;
            }
            baseType = parsedType;
            declaratorBegin = typeEnd;
        } else {
            declaratorBegin = begin;
        }
        // Find the declarator name, ignoring any initializer after `=`, `{`
        // or `[`.
        std::size_t cutoff = end;
        int nestedParen = 0, nestedBracket = 0, nestedBrace = 0, nestedAngle = 0;
        for (std::size_t i = declaratorBegin; i < end; ++i) {
            const std::string& text = tokens[i].text;
            if (text == "(") ++nestedParen;
            else if (text == ")") { if (nestedParen > 0) --nestedParen; }
            else if (text == "[") { if (nestedParen == 0) ++nestedBracket; }
            else if (text == "]") { if (nestedParen == 0 && nestedBracket > 0) --nestedBracket; }
            else if (text == "{") { if (nestedParen == 0) ++nestedBrace; }
            else if (text == "}") { if (nestedParen == 0 && nestedBrace > 0) --nestedBrace; }
            else if (text == "<") ++nestedAngle;
            else if (text == ">") { if (nestedAngle > 0) --nestedAngle; }
            if (nestedParen == 0 && nestedBracket == 0 && nestedBrace == 0 &&
                nestedAngle == 0 &&
                (text == "=" || text == "{" || text == "(" || text == "[" ||
                 text == ":")) {
                cutoff = i;
                break;
            }
        }
        std::size_t nameIndex = cutoff;
        while (nameIndex > declaratorBegin) {
            --nameIndex;
            if (tokens[nameIndex].ident &&
                !IsControlWord(tokens[nameIndex].text) &&
                !IsDeclarationQualifier(tokens[nameIndex].text)) {
                break;
            }
        }
        if (nameIndex < declaratorBegin || !tokens[nameIndex].ident) {
            continue;
        }
        UserMember member;
        member.name = tokens[nameIndex].text;
        member.kind = CompletionKind::Field;
        member.isPublic = isPublic;
        member.type = baseType;
        for (std::size_t k = begin; k < nameIndex; ++k) {
            if (tokens[k].text == "static") {
                member.isStatic = true;
                break;
            }
        }
        for (std::size_t k = declaratorBegin; k < nameIndex; ++k) {
            if (tokens[k].text == "*" || tokens[k].text == "&") {
                member.type += tokens[k].text;
            }
        }
        if (!member.name.empty() && !member.type.empty()) {
            type.members.push_back(std::move(member));
        }
    }
}

DocumentIndex BuildDocumentIndex(const std::string& text) {
    DocumentIndex index;
    index.clean = CompletionCleanSource(text);
    index.tokens = CompletionTokenize(index.clean);
    const std::size_t count = index.tokens.size();
    index.matching.assign(count, -1);
    std::vector<std::size_t> stack;
    for (std::size_t i = 0; i < count; ++i) {
        const std::string& text = index.tokens[i].text;
        if (text == "(" || text == "{" || text == "[") {
            stack.push_back(i);
        } else if (text == ")" || text == "}" || text == "]") {
            const char open = text == ")" ? '(' : (text == "}" ? '{' : '[');
            if (!stack.empty() && index.tokens[stack.back()].text[0] == open) {
                const std::size_t other = stack.back();
                stack.pop_back();
                index.matching[i] = static_cast<int>(other);
                index.matching[other] = static_cast<int>(i);
                if (text == "}") {
                    index.braces.emplace_back(other, i);
                }
            }
        }
    }

    // User classes and structs. Find each body and parse its direct members.
    for (std::size_t i = 0; i < count; ++i) {
        if (index.tokens[i].text != "class" && index.tokens[i].text != "struct") {
            continue;
        }
        UserType type;
        if (!ParseClassDefinitionAt(index, i, type)) {
            continue;
        }
        const std::size_t bodyEnd = type.bodyEnd;
        bool isPublic = index.tokens[i].text == "struct";
        std::size_t cursor = type.bodyBegin;
        while (cursor < bodyEnd) {
            const std::string& first = index.tokens[cursor].text;
            if ((first == "public" || first == "private" || first == "protected") &&
                cursor + 1 < bodyEnd && index.tokens[cursor + 1].text == ":") {
                isPublic = first == "public";
                cursor += 2;
                continue;
            }
            if (first == "template" && cursor + 1 < bodyEnd &&
                index.tokens[cursor + 1].text == "<") {
                int depth = 0;
                ++cursor;
                while (cursor < bodyEnd) {
                    if (index.tokens[cursor].text == "<") ++depth;
                    else if (index.tokens[cursor].text == ">") {
                        --depth;
                        if (depth == 0) { ++cursor; break; }
                    }
                    ++cursor;
                }
                continue;
            }
            if (first == "class" || first == "struct" || first == "union" ||
                first == "enum") {
                std::size_t scan = cursor + 1;
                while (scan < bodyEnd && index.tokens[scan].text != "{" &&
                       index.tokens[scan].text != ";") {
                    ++scan;
                }
                if (scan < bodyEnd && index.tokens[scan].text == "{" &&
                    index.matching[scan] >= 0) {
                    cursor = static_cast<std::size_t>(index.matching[scan]) + 1;
                    if (cursor < bodyEnd && index.tokens[cursor].text == ";") {
                        ++cursor;
                    }
                } else {
                    cursor = scan < bodyEnd ? scan + 1 : bodyEnd;
                }
                continue;
            }
            if (first == "using" || first == "typedef" || first == "friend" ||
                first == "static_assert" || first == "namespace") {
                std::size_t scan = cursor;
                while (scan < bodyEnd && index.tokens[scan].text != ";") {
                    if (index.tokens[scan].text == "{" && index.matching[scan] >= 0) {
                        scan = static_cast<std::size_t>(index.matching[scan]);
                    }
                    ++scan;
                }
                cursor = scan < bodyEnd ? scan + 1 : bodyEnd;
                continue;
            }
            const std::size_t declBegin = cursor;
            std::size_t firstParen = std::string::npos;
            bool hasMethodBody = false;
            int angle = 0;
            while (cursor < bodyEnd) {
                const std::string& text = index.tokens[cursor].text;
                if (text == "<") ++angle;
                else if (text == ">") { if (angle > 0) --angle; }
                if (text == "(" && angle == 0 && firstParen == std::string::npos) {
                    firstParen = cursor;
                    const int close = index.matching[cursor];
                    if (close > static_cast<int>(cursor) &&
                        close < static_cast<int>(bodyEnd)) {
                        cursor = static_cast<std::size_t>(close) + 1;
                        continue;
                    }
                }
                if (text == "{" && angle == 0 && index.matching[cursor] >= 0) {
                    if (firstParen != std::string::npos) {
                        hasMethodBody = true;
                        break;
                    }
                    cursor = static_cast<std::size_t>(index.matching[cursor]) + 1;
                    continue;
                }
                if (text == ";" && angle == 0) {
                    break;
                }
                ++cursor;
            }
            if (cursor >= bodyEnd) {
                break;
            }
            if (hasMethodBody) {
                // Body-ful method: parse its declaration range before `{`.
                ParseMemberDeclarations(index, type, isPublic, declBegin, cursor);
                cursor = static_cast<std::size_t>(index.matching[cursor]) + 1;
                if (cursor < bodyEnd && index.tokens[cursor].text == ";") {
                    ++cursor;
                }
            } else {
                ParseMemberDeclarations(index, type, isPublic, declBegin, cursor);
                cursor += 1; // consume ';'
            }
        }
        // Avoid adding a type twice when the class keyword is encountered in
        // an elaborated type specifier; only definitions have a body.
        bool duplicate = false;
        for (const UserType& existing : index.types) {
            if (existing.name == type.name) {
                duplicate = true;
                break;
            }
        }
        if (!duplicate && !type.name.empty()) {
            index.types.push_back(std::move(type));
        }
    }

    // Local / global variables and function parameters.
    for (std::size_t i = 0; i < count; ++i) {
        TryParseVariablesAt(index, i, count);
    }
    for (std::size_t i = 0; i + 1 < count; ++i) {
        if (index.tokens[i].text != "(" || index.matching[i] < 0) {
            continue;
        }
        const std::size_t nameIndex = i > 0 ? i - 1 : 0;
        if (i == 0 || !index.tokens[nameIndex].ident ||
            IsControlWord(index.tokens[nameIndex].text)) {
            continue;
        }
        std::size_t after = static_cast<std::size_t>(index.matching[i]) + 1;
        while (after < count &&
               (index.tokens[after].text == "const" ||
                index.tokens[after].text == "volatile" ||
                index.tokens[after].text == "override" ||
                index.tokens[after].text == "final" ||
                index.tokens[after].text == "noexcept")) {
            if (index.tokens[after].text == "noexcept" && after + 1 < count &&
                index.tokens[after + 1].text == "(" &&
                index.matching[after + 1] >= 0) {
                after = static_cast<std::size_t>(index.matching[after + 1]) + 1;
            } else {
                ++after;
            }
        }
        if (after >= count || index.tokens[after].text != "{" ||
            index.matching[after] < 0) {
            continue;
        }
        const std::size_t bodyOpen = after;
        const std::size_t bodyClose = static_cast<std::size_t>(index.matching[after]);
        std::size_t segmentStart = i + 1;
        int angle = 0, paren = 0, bracket = 0, brace = 0;
        auto addParam = [&](std::size_t begin, std::size_t end) {
            std::size_t at = begin;
            std::string typeText;
            std::string base;
            if (!ParseTypeSpecifier(index.tokens, at, end, typeText, base)) {
                return;
            }
            while (at < end &&
                   (index.tokens[at].text == "*" || index.tokens[at].text == "&")) {
                typeText += index.tokens[at].text;
                ++at;
            }
            if (at >= end || !index.tokens[at].ident ||
                IsControlWord(index.tokens[at].text)) {
                return;
            }
            UserVariable variable;
            variable.name = index.tokens[at].text;
            variable.type = typeText;
            variable.scopeBegin = index.tokens[bodyOpen].begin;
            variable.scopeEnd = index.tokens[bodyClose].end;
            variable.declaredAt = index.tokens[i].begin;
            index.variables.push_back(std::move(variable));
        };
        for (std::size_t k = i + 1; k <= static_cast<std::size_t>(index.matching[i]);
             ++k) {
            const std::string& text = index.tokens[k].text;
            if (k == static_cast<std::size_t>(index.matching[i]) ||
                (text == "," && angle == 0 && paren == 0 && bracket == 0 &&
                 brace == 0)) {
                addParam(segmentStart, k);
                segmentStart = k + 1;
                continue;
            }
            if (text == "<") ++angle;
            else if (text == ">") { if (angle > 0) --angle; }
            else if (text == "(") ++paren;
            else if (text == ")") { if (paren > 0) --paren; }
            else if (text == "[") ++bracket;
            else if (text == "]") { if (bracket > 0) --bracket; }
            else if (text == "{") ++brace;
            else if (text == "}") { if (brace > 0) --brace; }
        }
    }
    return index;
}

const UserType* FindIndexedType(const DocumentIndex& index, const std::string& name) {
    if (name.empty()) {
        return nullptr;
    }
    for (const UserType& type : index.types) {
        if (type.name == name) {
            return &type;
        }
    }
    return nullptr;
}

const UserType* CurrentIndexedType(const DocumentIndex& index, std::size_t caret) {
    const UserType* best = nullptr;
    for (const UserType& type : index.types) {
        if (type.bodyBegin < index.tokens.size() && type.bodyEnd < index.tokens.size() &&
            index.tokens[type.bodyBegin].begin <= caret &&
            caret <= index.tokens[type.bodyEnd].begin &&
            (!best || type.bodyBegin > best->bodyBegin)) {
            best = &type;
        }
    }
    return best;
}

const UserMember* FindIndexedMember(const DocumentIndex& index,
                                    const std::string& typeName,
                                    const std::string& memberName,
                                    bool includeNonPublic, int depth = 0) {
    if (depth > 16) {
        return nullptr;
    }
    const UserType* type = FindIndexedType(index, LastTypeSegment(typeName));
    if (!type) {
        return nullptr;
    }
    for (const UserMember& member : type->members) {
        if (member.name == memberName && (includeNonPublic || member.isPublic)) {
            return &member;
        }
    }
    for (const std::string& base : type->bases) {
        if (const UserMember* inherited =
                FindIndexedMember(index, base, memberName, includeNonPublic, depth + 1)) {
            return inherited;
        }
    }
    return nullptr;
}

std::string ResolveIndexedVariableType(const DocumentIndex& index,
                                       const std::string& name, std::size_t caret) {
    const UserVariable* best = nullptr;
    for (const UserVariable& variable : index.variables) {
        if (variable.name != name || variable.declaredAt >= caret ||
            caret < variable.scopeBegin || caret > variable.scopeEnd) {
            continue;
        }
        if (!best || variable.scopeBegin > best->scopeBegin ||
            (variable.scopeBegin == best->scopeBegin &&
             variable.declaredAt > best->declaredAt)) {
            best = &variable;
        }
    }
    return best && LastTypeSegment(best->type) != "auto" ? best->type : std::string();
}

std::size_t LastTokenBefore(const DocumentIndex& index, std::size_t offset) {
    std::size_t result = index.tokens.size();
    for (std::size_t i = 0; i < index.tokens.size(); ++i) {
        if (index.tokens[i].end <= offset) {
            result = i;
        } else {
            break;
        }
    }
    return result;
}

std::string ResolveIndexedExpressionType(const DocumentIndex& index,
                                         std::size_t tokenIndex, std::size_t caret,
                                         const UserType* current, int depth = 0) {
    if (depth > 16 || tokenIndex >= index.tokens.size()) {
        return {};
    }
    const DocToken& token = index.tokens[tokenIndex];
    if (token.text == "this") {
        return current ? current->name : std::string();
    }
    if (!token.ident) {
        return {};
    }
    std::string type = ResolveIndexedVariableType(index, token.text, caret);
    if (type.empty() && current) {
        const UserMember* member =
            FindIndexedMember(index, current->name, token.text, true);
        if (member && member->kind != CompletionKind::Method) {
            type = member->type;
        }
    }
    if (tokenIndex >= 2 &&
        (index.tokens[tokenIndex - 1].text == "." ||
         index.tokens[tokenIndex - 1].text == "->")) {
        const std::string prefixType = ResolveIndexedExpressionType(
            index, tokenIndex - 2, caret, current, depth + 1);
        if (const UserMember* member =
                FindIndexedMember(index, prefixType, token.text, false)) {
            if (member->kind != CompletionKind::Method) {
                type = member->type;
            }
        }
    }
    return type;
}
