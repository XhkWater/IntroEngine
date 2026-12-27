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

const BuiltinSymbol* FindFirstSymbol(const BuiltinSymbol* symbols, std::size_t count,
                                     std::string_view label) {
    for (std::size_t i = 0; i < count; ++i) {
        if (label == symbols[i].label) {
            return &symbols[i];
        }
    }
    return nullptr;
}

struct Candidate {
    CompletionItem item;
    int score = 0;
    int priority = 0;
    int order = 0;
    std::string sortLabel;
};

void AddCandidate(std::vector<Candidate>& candidates, const CompletionItem& item,
                  std::string_view prefix, int priority, int order) {
    const int score = MatchScore(item.label, prefix);
    if (score < 0) {
        return;
    }
    Candidate candidate;
    candidate.item = item;
    candidate.score = score;
    candidate.priority = priority;
    candidate.order = order;
    candidate.sortLabel = LowerAsciiCopy(item.label);
    candidates.push_back(std::move(candidate));
}

void AddEngineMembersForScope(const char* scope, bool staticOnly,
                              std::vector<Candidate>& candidates,
                              const std::string& prefix, int priority, int& order,
                              std::unordered_set<std::string>& emitted) {
    if (scope == nullptr || scope[0] == '\0' || staticOnly) {
        return;
    }
    const std::size_t count = sizeof(kEngineSymbols) / sizeof(kEngineSymbols[0]);
    for (std::size_t i = 0; i < count; ++i) {
        if (std::string_view(kEngineSymbols[i].scope) != scope) {
            continue;
        }
        const char* label = kEngineSymbols[i].label;
        if (label == nullptr || label[0] == '\0' ||
            !emitted.insert(label).second) {
            continue;
        }
        CompletionItem item;
        item.label = label;
        item.detail = kEngineSymbols[i].detail;
        item.insertText = label;
        item.kind = kEngineSymbols[i].kind;
        AddCandidate(candidates, item, prefix, priority, order++);
    }
}

void AddUserMembers(const DocumentIndex& index, const std::string& typeName,
                    bool includeNonPublic, bool staticOnly,
                    std::vector<Candidate>& candidates, const std::string& prefix,
                    int priority, int& order, const UserType* owner = nullptr) {
    const UserType* type = FindIndexedType(index, LastTypeSegment(typeName));
    if (!type) {
        return;
    }
    std::unordered_set<std::string> emitted;
    std::vector<std::string> pending;
    std::unordered_set<std::string> visited;
    pending.push_back(type->name);
    std::size_t cursor = 0;
    while (cursor < pending.size()) {
        const std::string currentName = pending[cursor++];
        if (!visited.insert(currentName).second) {
            continue;
        }
        const UserType* current = FindIndexedType(index, currentName);
        if (!current) {
            continue;
        }
        for (const UserMember& member : current->members) {
            if (!includeNonPublic && !member.isPublic) {
                continue;
            }
            if (staticOnly && !member.isStatic) {
                continue;
            }
            if (!emitted.insert(member.name).second) {
                continue;
            }
            CompletionItem item;
            item.label = member.name;
            item.insertText = member.name;
            item.kind = member.kind;
            item.detail = member.kind == CompletionKind::Method
                              ? member.signature
                              : (member.type + (member.isStatic ? " (static)" : ""));
            AddCandidate(candidates, item, prefix, priority, order++);
        }
        for (const std::string& base : current->bases) {
            const bool engineQualified = base.rfind("IE::", 0) == 0;
            const UserType* userBase =
                engineQualified ? nullptr : FindIndexedType(index, LastTypeSegment(base));
            if (userBase) {
                pending.push_back(userBase->name);
                continue;
            }
            // Script components inherit Start/Update/Destroy, GetComponent /
            // GetComponents and the transform_ field from IE::Component. Those
            // symbols live in the built-in table rather than this file.
            const std::string scope =
                engineQualified ? base : (base.empty() ? base : "IE::" + base);
            AddEngineMembersForScope(scope.c_str(), staticOnly, candidates, prefix,
                                     priority, order, emitted);
        }
        (void)owner;
    }
}

void AddSymbol(std::vector<Candidate>& candidates, const BuiltinSymbol& symbol,
               std::string_view prefix, int priority, int order) {
    CompletionItem item;
    item.label = symbol.label;
    item.detail = symbol.detail;
    item.insertText = symbol.label;
    item.kind = symbol.kind;
    AddCandidate(candidates, item, prefix, priority, order);
}

} // namespace

bool IsCompletionWordChar(char c) {
    const unsigned char u = static_cast<unsigned char>(c);
    return (u >= 'a' && u <= 'z') || (u >= 'A' && u <= 'Z') || (u >= '0' && u <= '9') ||
           u == '_';
}

bool IsCompletionWordStart(char c) {
    const unsigned char u = static_cast<unsigned char>(c);
    return (u >= 'a' && u <= 'z') || (u >= 'A' && u <= 'Z') || u == '_';
}

const char* CompletionKindGlyph(CompletionKind kind) {
    switch (kind) {
    case CompletionKind::Keyword:
        return "K";
    case CompletionKind::Type:
        return "T";
    case CompletionKind::Function:
        return "F";
    case CompletionKind::Method:
        return "M";
    case CompletionKind::Field:
        return "f";
    case CompletionKind::Constant:
        return "C";
    case CompletionKind::Enum:
        return "E";
    case CompletionKind::Namespace:
        return "N";
    case CompletionKind::Macro:
        return "P";
    case CompletionKind::Variable:
        return "V";
    }
    return "?";
}

CompletionResult CppCompletions(const std::string& text, std::size_t caretInput) {
    CompletionResult result;
    const std::size_t caret = std::min(caretInput, text.size());
    std::size_t start = caret;
    while (start > 0 && IsCompletionWordChar(text[start - 1])) {
        --start;
    }
    // Do not try to complete numbers or a word that starts with a digit.
    if (start < caret && !IsCompletionWordStart(text[start])) {
        return result;
    }
    result.replaceStart = start;
    result.replaceEnd = caret;
    result.prefix = text.substr(start, caret - start);
    const DocumentIndex documentIndex = BuildDocumentIndex(text);
    const UserType* currentType = CurrentIndexedType(documentIndex, caret);

    enum class Context { Global, Member, Scope };
    Context context = Context::Global;
    std::size_t qualifierEnd = start;
    if (start >= 2 && text[start - 2] == '-' && text[start - 1] == '>') {
        context = Context::Member;
        qualifierEnd = start - 2;
    } else if (start >= 1 && text[start - 1] == '.' &&
               !(start >= 2 && text[start - 2] == '.')) {
        context = Context::Member;
        qualifierEnd = start - 1;
    } else if (start >= 2 && text[start - 2] == ':' && text[start - 1] == ':') {
        context = Context::Scope;
        qualifierEnd = start - 2;
    }
    result.memberAccess = context == Context::Member;

    std::string receiver;
    std::string templateReceiver;
    if (context == Context::Member) {
        receiver = WordBefore(text, qualifierEnd);
        if (receiver.empty() && qualifierEnd > 0 && text[qualifierEnd - 1] == '>') {
            int depth = 0;
            std::size_t scan = qualifierEnd;
            while (scan > 0) {
                --scan;
                if (text[scan] == '>') {
                    ++depth;
                } else if (text[scan] == '<') {
                    --depth;
                    if (depth == 0) {
                        break;
                    }
                }
            }
            if (depth == 0 && text[scan] == '<') {
                templateReceiver = text.substr(scan + 1, qualifierEnd - scan - 2);
            }
        }
    } else if (context == Context::Scope) {
        std::size_t at = qualifierEnd;
        while (at > 0) {
            const char c = text[at - 1];
            if (IsCompletionWordChar(c) || c == ':') {
                --at;
            } else if (std::isspace(static_cast<unsigned char>(c))) {
                std::size_t probe = at;
                while (probe > 0 && std::isspace(static_cast<unsigned char>(text[probe - 1]))) {
                    --probe;
                }
                if (probe > 0 && (IsCompletionWordChar(text[probe - 1]) || text[probe - 1] == ':')) {
                    at = probe;
                } else {
                    break;
                }
            } else {
                break;
            }
        }
        std::string qualifier = text.substr(at, qualifierEnd - at);
        while (!qualifier.empty() && qualifier.front() == ':') {
            qualifier.erase(0, 1);
        }
        result.qualifier = qualifier;
    }

    std::vector<Candidate> candidates;
    int order = 0;
    const std::size_t engineCount = sizeof(kEngineSymbols) / sizeof(kEngineSymbols[0]);
    const std::size_t stdCount = sizeof(kStdSymbols) / sizeof(kStdSymbols[0]);
    const std::size_t globalCount = sizeof(kGlobalSymbols) / sizeof(kGlobalSymbols[0]);

    if (context == Context::Global) {
        for (const UserType& type : documentIndex.types) {
            CompletionItem item;
            item.label = type.name;
            item.detail = "class " + type.name + "（当前文件）";
            item.insertText = type.name;
            item.kind = CompletionKind::Type;
            AddCandidate(candidates, item, result.prefix, 0, order++);
        }
        if (currentType) {
            AddUserMembers(documentIndex, currentType->name, true, false, candidates,
                           result.prefix, 0, order, currentType);
        }
        for (const UserVariable& variable : documentIndex.variables) {
            if (variable.declaredAt >= caret || caret < variable.scopeBegin ||
                caret > variable.scopeEnd) {
                continue;
            }
            CompletionItem item;
            item.label = variable.name;
            item.detail = variable.type;
            item.insertText = variable.name;
            item.kind = CompletionKind::Variable;
            AddCandidate(candidates, item, result.prefix, 0, order++);
        }
        for (std::size_t i = 0; i < engineCount; ++i) {
            if (kEngineSymbols[i].scope[0] == '\0') {
                AddSymbol(candidates, kEngineSymbols[i], result.prefix, 1, order++);
            }
        }
        // Common C++ standard names are available unqualified so typing a
        // prefix such as `ne` offers nearbyint / negate / next just like a
        // file that has `using namespace std;`.
        for (std::size_t i = 0; i < stdCount; ++i) {
            if (std::string_view(kStdSymbols[i].scope) == "std") {
                AddSymbol(candidates, kStdSymbols[i], result.prefix, 2, order++);
            }
        }
        for (std::size_t i = 0; i < globalCount; ++i) {
            AddSymbol(candidates, kGlobalSymbols[i], result.prefix, 1, order++);
        }
        for (const KeywordEntry& keyword : kKeywords) {
            CompletionItem item;
            item.label = keyword.label;
            item.detail = keyword.detail;
            item.insertText = keyword.label;
            item.kind = CompletionKind::Keyword;
            AddCandidate(candidates, item, result.prefix, 1, order++);
        }
        // Symbols brought in by `using namespace IE;`.
        if (text.find("using namespace IE") != std::string::npos) {
            for (std::size_t i = 0; i < engineCount; ++i) {
                if (std::string_view(kEngineSymbols[i].scope) == "IE") {
                    AddSymbol(candidates, kEngineSymbols[i], result.prefix, 1, order++);
                }
            }
        }
    } else if (context == Context::Scope) {
        const std::string& qualifier = result.qualifier;
        const std::string typeQualifier = LastTypeSegment(qualifier);
        const UserType* userScope = FindIndexedType(documentIndex, typeQualifier);
        if (userScope) {
            const bool includeNonPublic =
                currentType && currentType->name == userScope->name;
            AddUserMembers(documentIndex, userScope->name, includeNonPublic, true,
                           candidates, result.prefix, 0, order, currentType);
        }
        for (std::size_t i = 0; i < engineCount; ++i) {
            if (qualifier == kEngineSymbols[i].scope) {
                AddSymbol(candidates, kEngineSymbols[i], result.prefix, 1, order++);
            }
        }
        for (std::size_t i = 0; i < stdCount; ++i) {
            if (qualifier == kStdSymbols[i].scope) {
                AddSymbol(candidates, kStdSymbols[i], result.prefix, 1, order++);
            }
        }
        if (qualifier == "std" || qualifier == "IE") {
            // `std::` and `IE::` above already enumerate their direct scope.
            // Nested members are intentionally not listed without another `::`.
        }
    } else {
        const std::size_t lastTokenIndex = LastTokenBefore(documentIndex, qualifierEnd);
        std::string indexedReceiverType;
        if (templateReceiver.empty() && lastTokenIndex < documentIndex.tokens.size()) {
            indexedReceiverType = ResolveIndexedExpressionType(
                documentIndex, lastTokenIndex, caret, currentType);
        }
        std::string receiverType =
            !templateReceiver.empty()
                ? templateReceiver
                : (!indexedReceiverType.empty()
                       ? LastTypeSegment(indexedReceiverType)
                       : InferReceiverType(text, caret, receiver));
        const bool throughThis =
            lastTokenIndex < documentIndex.tokens.size() &&
            documentIndex.tokens[lastTokenIndex].text == "this";
        const bool userReceiver =
            FindIndexedType(documentIndex, LastTypeSegment(receiverType)) != nullptr;
        // A template receiver may still carry `IE::Transform` / `const T*`.
        if (!receiverType.empty() && receiverType.find(':') != std::string::npos) {
            receiverType = LastTypeSegment(receiverType);
        }
        if (receiverType.empty() && !receiver.empty()) {
            // If the receiver is itself a type-ish identifier (e.g. `Vector3::`)
            // it is handled by the scope path, not here.
        }
        std::vector<std::string> scopes;
        if (!receiverType.empty()) {
            scopes.push_back(receiverType);
            scopes.push_back("IE::" + receiverType);
            scopes.push_back("std::" + receiverType);
        }
        auto addScopedMembers = [&]() {
            for (std::size_t i = 0; i < engineCount; ++i) {
                const std::string scope = kEngineSymbols[i].scope;
                if (std::find(scopes.begin(), scopes.end(), scope) != scopes.end()) {
                    AddSymbol(candidates, kEngineSymbols[i], result.prefix, 1, order++);
                }
            }
            for (std::size_t i = 0; i < stdCount; ++i) {
                const std::string scope = kStdSymbols[i].scope;
                if (std::find(scopes.begin(), scopes.end(), scope) != scopes.end()) {
                    AddSymbol(candidates, kStdSymbols[i], result.prefix, 1, order++);
                }
            }
        };
        if (userReceiver) {
            AddUserMembers(documentIndex, receiverType, throughThis, false, candidates,
                           result.prefix, 0, order, currentType);
        }
        addScopedMembers();
        if (!userReceiver && candidates.empty()) {
            // Unknown receiver type: keep completion useful by listing every
            // engine/std member. This mirrors the fallback behaviour of the
            // original editor's lightweight completion rather than guessing a
            // wrong specific type.
            for (std::size_t i = 0; i < engineCount; ++i) {
                if (kEngineSymbols[i].scope[0] != '\0') {
                    AddSymbol(candidates, kEngineSymbols[i], result.prefix, 2, order++);
                }
            }
            for (std::size_t i = 0; i < stdCount; ++i) {
                if (kStdSymbols[i].scope[0] != '\0') {
                    AddSymbol(candidates, kStdSymbols[i], result.prefix, 2, order++);
                }
            }
        }
    }

    // Identifiers already present in the open document. These are useful for
    // project classes (e.g. DemoSpinner) and local variable names. Use a small
    // word scanner; no full C++ parse is attempted.
    if (context == Context::Global) {
        std::unordered_set<std::string> seen;
        std::size_t at = 0;
        while (at < text.size()) {
            if (!IsCompletionWordStart(text[at])) {
                ++at;
                continue;
            }
            const std::size_t begin = at++;
            while (at < text.size() && IsCompletionWordChar(text[at])) {
                ++at;
            }
            const std::string word = text.substr(begin, at - begin);
            if (word.size() < 2 || word == result.prefix || seen.count(word) != 0) {
                continue;
            }
            // Skip words belonging to the fragment at the caret only once.
            if (begin == start && at == caret) {
                continue;
            }
            // Do not repeat built-in labels as document words.
            if (FindFirstSymbol(kEngineSymbols, engineCount, word) ||
                FindFirstSymbol(kStdSymbols, stdCount, word) ||
                FindFirstSymbol(kGlobalSymbols, globalCount, word)) {
                continue;
            }
            bool isKeyword = false;
            for (const KeywordEntry& keyword : kKeywords) {
                if (word == keyword.label) {
                    isKeyword = true;
                    break;
                }
            }
            if (isKeyword) {
                continue;
            }
            seen.insert(word);
            CompletionItem item;
            item.label = word;
            item.detail = "当前文件";
            item.insertText = word;
            item.kind = CompletionKind::Variable;
            AddCandidate(candidates, item, result.prefix, 3, order++);
        }
    }

    const bool emptyPrefix = result.prefix.empty();
    std::sort(candidates.begin(), candidates.end(),
              [&](const Candidate& a, const Candidate& b) {
                  if (a.score != b.score) {
                      return a.score < b.score;
                  }
                  if (a.priority != b.priority) {
                      return a.priority < b.priority;
                  }
                  if (!emptyPrefix && a.item.label.size() != b.item.label.size()) {
                      return a.item.label.size() < b.item.label.size();
                  }
                  if (a.sortLabel != b.sortLabel) {
                      return a.sortLabel < b.sortLabel;
                  }
                  return a.order < b.order;
              });

    std::unordered_set<std::string> emitted;
    constexpr std::size_t kMaxItems = 400;
    for (const Candidate& candidate : candidates) {
        if (emitted.count(candidate.item.label) != 0) {
            continue;
        }
        emitted.insert(candidate.item.label);
        result.items.push_back(candidate.item);
        if (result.items.size() >= kMaxItems) {
            break;
        }
    }
    return result;
}
