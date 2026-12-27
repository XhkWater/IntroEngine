#include "editor/code/code_editor.h"

#include "render/draw.h"
#include "render/font.h"
#include "render/icons.h"
#include "core/log.h"
#include "core/platform.h"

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
#include "parts/code_editor_part01.ipp"
#include "parts/code_editor_part02.ipp"
#include "parts/code_editor_part03.ipp"
#include "parts/code_editor_part04.ipp"
} // namespace intro
