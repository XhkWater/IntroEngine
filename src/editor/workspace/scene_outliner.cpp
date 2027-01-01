#include "editor/workspace/editor_workspace.h"
#include "core/i18n.h"

#include "render/draw.h"
#include "render/font.h"
#include "render/icons.h"
#include "core/log.h"
#include "core/platform.h"

#include <GLFW/glfw3.h>

#include <algorithm>
#include <cmath>
#include <cwchar>
#include <utility>

namespace intro {

#include "details/scene_outliner_panel.inl"
#include "details/scene_outliner_rows.inl"
#include "details/scene_outliner_selection.inl"
#include "details/scene_outliner_actions.inl"
#include "details/scene_outliner_render.inl"
} // namespace intro
