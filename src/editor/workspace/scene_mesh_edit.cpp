#include "editor/workspace/editor_workspace.h"
#include "core/i18n.h"

#include "render/draw.h"
#include "render/font.h"
#include "render/gpu/gpu_shadow.h"
#include "render/icons.h"
#include "scene/scene_material.h"
#include "render/scene_projection.h"

#include <GLFW/glfw3.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cmath>
#include <condition_variable>
#include <cstdlib>
#include <cstring>
#include <cstdint>
#include <functional>
#include <limits>
#include <map>
#include <mutex>
#include <set>
#include <string>
#include <thread>
#include <tuple>
#include <unordered_map>
#include <utility>
#include <vector>

namespace intro {

#include "details/scene_mesh_support.inl"
#include "details/scene_mesh_camera.inl"
#include "details/scene_mesh_shading.inl"
#include "details/scene_mesh_raster.inl"
#include "details/scene_mesh_operations.inl"
#include "details/scene_mesh_editing.inl"
#include "details/scene_mesh_draw_objects.inl"
#include "details/scene_mesh_overlay.inl"
#include "details/scene_mesh_uv_editor.inl"
#include "details/scene_mesh_draw_editor.inl"
} // namespace intro
