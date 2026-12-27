#include "ui/pages/add_page.h"

#include "render/draw.h"
#include "render/font.h"
#include "render/icons.h"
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
#include "parts/add_page_part01.ipp"
#include "parts/add_page_part02.ipp"
} // namespace intro
