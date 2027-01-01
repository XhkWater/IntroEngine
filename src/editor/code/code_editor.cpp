#include "editor/code/code_editor.h"

#include "render/draw.h"
#include "render/font.h"
#include "render/icons.h"
#include "core/log.h"
#include "core/i18n.h"
#include "core/platform.h"
#include "ui/shortcuts.h"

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

#include "details/code_editor_language.inl"
#include "details/code_editor_documents.inl"
#include "details/code_editor_editing.inl"
#include "details/code_editor_search.inl"
#include "details/code_editor_completion.inl"
#include "details/code_editor_input.inl"
#include "details/code_editor_render.inl"
} // namespace intro
