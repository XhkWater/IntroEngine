#include "editor/workspace/editor_workspace.h"

#include "render/draw.h"
#include "render/font.h"
#include "render/icons.h"
#include "core/log.h"
#include "material/material_editor.h"
#include "core/platform.h"
#include "scene/scene_material.h"
#include "render/scene_projection.h"

#include <GLFW/glfw3.h>

#include <algorithm>
#include <cerrno>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cwchar>
#include <cwctype>
#include <fstream>
#include <functional>
#include <sstream>
#include <utility>

#include <nlohmann/json.hpp>

namespace intro {
#include "parts/editor_workspace_part01.ipp"
#include "parts/editor_workspace_part02.ipp"
#include "parts/editor_workspace_part03.ipp"
#include "parts/editor_workspace_part04.ipp"
#include "parts/editor_workspace_part05.ipp"
#include "parts/editor_workspace_part06.ipp"
#include "parts/editor_workspace_part07.ipp"
#include "parts/editor_workspace_part08.ipp"
#include "parts/editor_workspace_part09.ipp"
#include "parts/editor_workspace_part10.ipp"
} // namespace intro
