#include "scene/scene.h"
#include "scene/scene_material.h"
#include "script/scripting.h"
#include "core/i18n.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <fstream>
#include <functional>
#include <limits>
#include <sstream>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <utility>

#include <nlohmann/json.hpp>

namespace intro {

#include "details/scene_support.inl"
#include "details/scene_mesh_geometry.inl"
#include "details/scene_light_camera.inl"
#include "details/scene_document.inl"
#include "details/scene_hierarchy_clipboard.inl"
#include "details/scene_serialization.inl"
#include "details/scene_import.inl"
} // namespace intro
