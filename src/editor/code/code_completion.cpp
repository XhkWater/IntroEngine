#include "editor/code/code_completion.h"
#include "core/i18n.h"

#include <algorithm>
#include <cctype>
#include <string_view>
#include <unordered_set>

namespace intro {

#include "details/code_completion_symbols.inl"
#include "details/code_completion_document_index.inl"
#include "details/code_completion_engine.inl"
} // namespace intro
