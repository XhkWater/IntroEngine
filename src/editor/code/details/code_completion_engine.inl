// Candidate collection and the public C++ completion engine.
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
            } else if (c == ' ' || c == '\t') {
                // Permit spaces inside a qualified-id (`IE :: ForceMode ::`)
                // but never walk across a line break: a previous line ending
                // with `::` or an identifier must not become part of this
                // line's qualifier (`IE::ForceMode::` at the start of a line
                // previously resolved as `Something\nIE::ForceMode` and
                // returned no enumerators).
                std::size_t probe = at;
                while (probe > 0 && (text[probe - 1] == ' ' || text[probe - 1] == '\t')) {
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
            item.detail = "class " + type.name + Tr("（当前文件）");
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
            item.detail = Tr("当前文件");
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
