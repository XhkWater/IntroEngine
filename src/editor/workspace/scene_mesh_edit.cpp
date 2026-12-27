#include "editor/workspace/editor_workspace.h"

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
#include "parts/scene_mesh_edit_part01.ipp"
#include "parts/scene_mesh_edit_part02.ipp"
#include "parts/scene_mesh_edit_part03.ipp"
#include "parts/scene_mesh_edit_part04.ipp"
#include "parts/scene_mesh_edit_part05.ipp"
#include "parts/scene_mesh_edit_part06.ipp"
#include "parts/scene_mesh_edit_part07.ipp"
#include "parts/scene_mesh_edit_part08.ipp"
} // namespace intro
