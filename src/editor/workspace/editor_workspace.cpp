#include "editor/workspace/editor_workspace.h"

#include "editor/terminal/terminal.h"
#include "project/packaging.h"
#include "render/draw.h"
#include "render/font.h"
#include "render/icons.h"
#include "core/i18n.h"
#include "core/log.h"
#include "material/material_editor.h"
#include "core/platform.h"
#include "project/project_scene_list.h"
#include "project/project_store.h"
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

#include "details/editor_workspace_core.inl"
#include "details/editor_workspace_layout.inl"
#include "details/editor_workspace_scenes.inl"
#include "details/editor_workspace_scripts.inl"
#include "details/editor_workspace_scene_view.inl"
#include "details/editor_workspace_scene_tools.inl"
#include "details/scene_primitive_panel.inl"
#include "details/scene_action_editor.inl"
#include "details/editor_workspace_panels.inl"
#include "details/editor_workspace_explorer.inl"
#include "details/editor_workspace_explorer_selection.inl"
#include "details/editor_workspace_explorer_editing.inl"
#include "details/editor_workspace_input.inl"
#include "details/editor_workspace_viewport_render.inl"
#include "details/editor_workspace_chrome_render.inl"
} // namespace intro
