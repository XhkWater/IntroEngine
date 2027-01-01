#include "ui/pages/add_page.h"

#include "render/draw.h"
#include "render/font.h"
#include "render/icons.h"
#include "core/i18n.h"
#include "core/log.h"
#include "material/material_graph.h"
#include "core/platform.h"

#include <GLFW/glfw3.h>

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cwctype>
#include <fstream>
#include <utility>

namespace intro {

#include "details/add_page_support.inl"
#include "details/add_page_tree.inl"
#include "details/add_page_inline_edit.inl"
#include "details/add_page_actions.inl"
#include "details/add_page_render.inl"
} // namespace intro
