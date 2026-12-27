#include "editor/workspace/editor_workspace.h"

#include "render/draw.h"
#include "render/font.h"
#include "render/icons.h"
#include "core/platform.h"
#include "scene/scene_material.h"

#include <GLFW/glfw3.h>

#include <algorithm>
#include <cctype>
#include <cerrno>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <limits>
#include <sstream>
#include <string>

namespace intro {
#include "parts/scene_properties_part01.ipp"
#include "parts/scene_properties_part02.ipp"
#include "parts/scene_properties_part03.ipp"
} // namespace intro
