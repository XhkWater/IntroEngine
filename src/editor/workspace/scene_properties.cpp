#include "editor/workspace/editor_workspace.h"
#include "core/i18n.h"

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
#include <functional>
#include <limits>
#include <sstream>
#include <string>

namespace intro {

#include "details/scene_properties_fields.inl"
#include "details/scene_properties_layout.inl"
#include "details/scene_properties_interaction.inl"
#include "details/scene_properties_popup.inl"
#include "details/scene_properties_render.inl"
} // namespace intro
